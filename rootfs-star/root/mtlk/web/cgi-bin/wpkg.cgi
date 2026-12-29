#!/bin/sh
# Hardened Package Manager (wpkg) JSON CGI backend for Cisco Linksys WAP610N
set -f
[ -r /lib/wap610n_conf.sh ] && . /lib/wap610n_conf.sh

json_err() {
	_st="$1"
	_msg="$2"
	echo "Status: $_st"
	echo "Content-Type: application/json"
	echo "Pragma: no-cache"
	echo "Cache-Control: no-store"
	echo ""
	printf '{"status":"error","message":"%s"}\n' "$_msg"
	exit 0
}

# Authenticate request fail-closed
if [ -n "$HTTP_AUTHORIZATION" ]; then
	ADMIN_USER=$(wap_admin_user)
	ADMIN_PASS=$(wap_admin_pass)
	AUTH_IN=$(printf '%s' "$HTTP_AUTHORIZATION" | sed 's/^[Bb]asic //')
	EXPECTED_AUTH=$(printf '%s' "${ADMIN_USER}:$ADMIN_PASS" | uuencode -m - 2>/dev/null | sed '1d;$d' | tr -d '\r\n')
	if [ -z "$ADMIN_PASS" ] || [ -z "$EXPECTED_AUTH" ] || [ "$AUTH_IN" != "$EXPECTED_AUTH" ]; then
		json_err "401 Unauthorized" "Unauthorized"
	fi
elif [ -z "$REMOTE_USER" ]; then
	json_err "401 Unauthorized" "Unauthorized"
fi

# CSRF / Same-Origin check on mutating requests
if ! wap_cgi_check_origin; then
	json_err "403 Forbidden" "Cross-origin request rejected"
fi

url_decode() {
	case "$1" in
		*[%+]*) ;;
		*) printf '%s' "$1"; return 0 ;;
	esac
	printf '%s' "$1" | awk '
	BEGIN {
		for (i = 0; i < 256; i++) hex[sprintf("%02x", i)] = sprintf("%c", i)
		for (i = 0; i < 256; i++) hex[sprintf("%02X", i)] = sprintf("%c", i)
	}
	{
		gsub(/\+/, " ", $0)
		out = ""
		n = length($0)
		for (i = 1; i <= n; i++) {
			c = substr($0, i, 1)
			if (c == "%" && i + 2 <= n) {
				code = substr($0, i + 1, 2)
				if (code in hex) {
					out = out hex[code]
					i += 2
					continue
				}
			}
			out = out c
		}
		printf "%s", out
	}'
}

json_esc() {
	awk '
		BEGIN { first = 1 }
		{
			if (!first) printf "\\n"
			first = 0
			gsub(/\\/, "\\\\")
			gsub(/"/, "\\\"")
			gsub(/\r/, "")
			gsub(/\t/, "\\t")
			printf "%s", $0
		}
	'
}

QUERY="${QUERY_STRING:-}"
if [ "$REQUEST_METHOD" = "POST" ] && [ -n "$CONTENT_LENGTH" ]; then
	case "$CONTENT_LENGTH" in
		*[!0-9]*) CONTENT_LENGTH=0 ;;
	esac
	if [ "$CONTENT_LENGTH" -gt 1024 ] 2>/dev/null; then
		json_err "413 Payload Too Large" "Payload too large"
	fi
	if [ "$CONTENT_LENGTH" -gt 0 ] 2>/dev/null; then
		POST_DATA=$(head -c "$CONTENT_LENGTH" 2>/dev/null)
		[ -z "$QUERY" ] && QUERY="$POST_DATA" || QUERY="${QUERY}&${POST_DATA}"
	fi
fi

ACTION=""
PKG=""
REPO_URL=""
AUTO_RESTORE=""
OLD_IFS="$IFS"
IFS='&'
for kv in $QUERY; do
	key="${kv%%=*}"
	val="${kv#*=}"
	[ "$key" = "$kv" ] && val=""
	case "$val" in
		*[%+]*) val=$(url_decode "$val" | tr -d '\r\n') ;;
		*) val="${val%${_WAP_CR}}" ;;
	esac
	case "$key" in
		action) ACTION="$val" ;;
		pkg) PKG="$val" ;;
		repo_url) REPO_URL="$val" ;;
		auto_restore) AUTO_RESTORE="$val" ;;
	esac
done
IFS="$OLD_IFS"

if [ -n "$REQUEST_METHOD" ] && [ "$REQUEST_METHOD" != "GET" ] && [ "$REQUEST_METHOD" != "POST" ]; then
	json_err "405 Method Not Allowed" "Method Not Allowed"
fi

if [ "$ACTION" = "status" ] || { [ "$REQUEST_METHOD" = "GET" ] && [ -z "$ACTION" ]; }; then
	echo "Content-Type: application/json"
	echo "Pragma: no-cache"
	echo "Cache-Control: no-store"
	echo ""
	/bin/wpkg status --json 2>/dev/null || echo '{"status":"error","message":"wpkg unavailable"}'
	exit 0
fi

if [ "$REQUEST_METHOD" = "GET" ]; then
	json_err "405 Method Not Allowed" "POST required for package operations"
fi

valid_pkg() {
	case "$1" in
		''|-*|*[!A-Za-z0-9._+-]*) return 1 ;;
		*) return 0 ;;
	esac
}

OUT_TMP="/tmp/wpkg_cgi.$$"
trap 'rm -f "$OUT_TMP" 2>/dev/null || true' 0
trap 'rm -f "$OUT_TMP" 2>/dev/null || true; exit 130' 1 2 15

RC=0
SAVE_FLASH=0
case "$ACTION" in
	update)
		/bin/wpkg update >"$OUT_TMP" 2>&1 || RC=$?
		;;
	install)
		valid_pkg "$PKG" || json_err "400 Bad Request" "Invalid package name"
		/bin/wpkg install "$PKG" >"$OUT_TMP" 2>&1 || RC=$?
		[ "$RC" -eq 0 ] && SAVE_FLASH=1
		;;
	remove)
		valid_pkg "$PKG" || json_err "400 Bad Request" "Invalid package name"
		/bin/wpkg remove "$PKG" >"$OUT_TMP" 2>&1 || RC=$?
		[ "$RC" -eq 0 ] && SAVE_FLASH=1
		;;
	upgrade)
		if [ -n "$PKG" ]; then
			valid_pkg "$PKG" || json_err "400 Bad Request" "Invalid package name"
			/bin/wpkg upgrade "$PKG" >"$OUT_TMP" 2>&1 || RC=$?
		else
			/bin/wpkg upgrade >"$OUT_TMP" 2>&1 || RC=$?
		fi
		[ "$RC" -eq 0 ] && SAVE_FLASH=1
		;;
	restore)
		/bin/wpkg restore >"$OUT_TMP" 2>&1 || RC=$?
		;;
	clean)
		/bin/wpkg clean >"$OUT_TMP" 2>&1 || RC=$?
		;;
	set_repo)
		case "$REPO_URL" in
			http://*|https://*)
				case "$REPO_URL" in
					*[[:space:]\'\"\`\;\|\&\$\<\>\(\)]*) json_err "400 Bad Request" "Invalid repository URL" ;;
				esac
				;;
			*) json_err "400 Bad Request" "Repository URL must start with http:// or https://" ;;
		esac
		case "$AUTO_RESTORE" in 0|1) ;; *) AUTO_RESTORE="1" ;; esac
		/bin/wpkg set-repo "$REPO_URL" "$AUTO_RESTORE" >"$OUT_TMP" 2>&1 || RC=$?
		[ "$RC" -eq 0 ] && SAVE_FLASH=1
		;;
	*)
		json_err "400 Bad Request" "Unsupported package action"
		;;
esac

if [ "$SAVE_FLASH" -eq 1 ] && [ -x /bin/config_save.sh ]; then
	/bin/config_save.sh </dev/null >/dev/null 2>&1 &
fi

ESC_OUT=$(json_esc < "$OUT_TMP" 2>/dev/null)
STATE_JSON=$(/bin/wpkg status --json 2>/dev/null)
[ -n "$STATE_JSON" ] || STATE_JSON='{}'
ST="success"
[ "$RC" -ne 0 ] && ST="error"

echo "Content-Type: application/json"
echo "Pragma: no-cache"
echo "Cache-Control: no-store"
echo ""
printf '{"status":"%s","output":"%s","state":%s}\n' "$ST" "$ESC_OUT" "$STATE_JSON"
