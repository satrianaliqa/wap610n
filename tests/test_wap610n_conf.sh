#!/bin/sh
# POSIX /bin/sh unit test suite for rootfs-star/lib/wap610n_conf.sh
# Runs with `set -f` (noglob) enabled to mirror CGI execution on BusyBox 1.8.1.

set -f

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
ROOT_DIR=$(cd "$SCRIPT_DIR/.." && pwd)
CONF_LIB="$ROOT_DIR/rootfs-star/lib/wap610n_conf.sh"

if [ ! -r "$CONF_LIB" ]; then
	printf 'FAIL: cannot read %s\n' "$CONF_LIB" >&2
	exit 1
fi

# shellcheck source=../rootfs-star/lib/wap610n_conf.sh
. "$CONF_LIB"

TMP_DIR=$(mktemp -d)
SYSCONF_BACKUP=""
SYSCONF_TOUCHED=0

cleanup() {
	if [ "$SYSCONF_TOUCHED" = "1" ]; then
		if [ -n "$SYSCONF_BACKUP" ] && [ -f "$SYSCONF_BACKUP" ]; then
			mv -f "$SYSCONF_BACKUP" /tmp/sys.conf 2>/dev/null || true
		else
			rm -f /tmp/sys.conf 2>/dev/null || true
		fi
	fi
	rm -rf "$TMP_DIR"
}
trap cleanup EXIT INT TERM

PASS=0
FAIL=0

assert_eq() {
	_name="$1"
	_expected="$2"
	_actual="$3"
	if [ "$_actual" = "$_expected" ]; then
		PASS=$((PASS + 1))
	else
		FAIL=$((FAIL + 1))
		printf '  FAIL [%s]: expected [%s], got [%s]\n' "$_name" "$_expected" "$_actual" >&2
	fi
}

assert_rc() {
	_name="$1"
	_expected="$2"
	_actual="$3"
	if [ "$_actual" = "$_expected" ]; then
		PASS=$((PASS + 1))
	else
		FAIL=$((FAIL + 1))
		printf '  FAIL [%s]: expected rc=%s, got rc=%s\n' "$_name" "$_expected" "$_actual" >&2
	fi
}

CR=$(printf '\r')
TAB=$(printf '\t')

# ------------------------------------------------------------------
# 1. wap_trim_ws
# ------------------------------------------------------------------
assert_eq "trim_spaces" "hello" "$(wap_trim_ws "   hello   ")"
assert_eq "trim_tabs" "hello" "$(wap_trim_ws "${TAB}${TAB}hello${TAB}")"
assert_eq "trim_cr" "hello" "$(wap_trim_ws "hello${CR}")"
assert_eq "trim_mixed" "hello   world" "$(wap_trim_ws " ${TAB} hello   world ${TAB}${CR}")"
assert_eq "trim_empty" "" "$(wap_trim_ws "  ${TAB} ${CR}")"
assert_eq "trim_glob_safe" "*foo? [a-z]" "$(wap_trim_ws "  *foo? [a-z]  ")"

# ------------------------------------------------------------------
# 2. wap_conf_get_file
# ------------------------------------------------------------------
TEST_CONF="$TMP_DIR/test.conf"
{
	printf '# comment line\n'
	printf '  SpaceKey  =  space_val  \n'
	printf '%sTabKey%s=%stab_val%s\n' "$TAB" "$TAB" "$TAB" "$TAB"
	printf 'CrKey = cr_val%s\n' "$CR"
	printf 'DupKey = first_val\n'
	printf 'DupKey = second_val\n'
	printf 'DupKey = last_val\n'
	printf 'Host = short_host\n'
	printf 'HostName = full_hostname\n'
	printf 'EqVal = a=b=c\n'
	printf 'EmptyVal =   \n'
	printf 'GlobVal = *.[0-9]?\n'
	printf 'NonProc_ESSID = My Home WiFi  \n'
	printf 'NonProc_WPA_Personal_PSK =  lead_and_trail %s\n' "$CR"
	printf 'Wildcard_ESSID=NoSpaceAfterEq\n'
	printf 'EmptyPreserved = \n'
} > "$TEST_CONF"

VAL=$(wap_conf_get_file "$TEST_CONF" "SpaceKey" "def")
RC=$?
assert_rc "conf_spaces_rc" "0" "$RC"
assert_eq "conf_spaces_val" "space_val" "$VAL"

VAL=$(wap_conf_get_file "$TEST_CONF" "TabKey" "def")
RC=$?
assert_rc "conf_tabs_rc" "0" "$RC"
assert_eq "conf_tabs_val" "tab_val" "$VAL"

VAL=$(wap_conf_get_file "$TEST_CONF" "CrKey" "def")
RC=$?
assert_rc "conf_crlf_rc" "0" "$RC"
assert_eq "conf_crlf_val" "cr_val" "$VAL"

VAL=$(wap_conf_get_file "$TEST_CONF" "DupKey" "def")
RC=$?
assert_rc "conf_last_wins_rc" "0" "$RC"
assert_eq "conf_last_wins_val" "last_val" "$VAL"

assert_eq "conf_exact_key_short" "short_host" "$(wap_conf_get_file "$TEST_CONF" "Host" "def")"
assert_eq "conf_exact_key_long" "full_hostname" "$(wap_conf_get_file "$TEST_CONF" "HostName" "def")"
assert_eq "conf_equals_in_val" "a=b=c" "$(wap_conf_get_file "$TEST_CONF" "EqVal" "def")"
assert_eq "conf_glob_val" "*.[0-9]?" "$(wap_conf_get_file "$TEST_CONF" "GlobVal" "def")"

# preserve_spaces=1 (SSID / PSK)
VAL=$(wap_conf_get_file "$TEST_CONF" "NonProc_ESSID" "def" 1)
RC=$?
assert_rc "conf_preserve_ssid_rc" "0" "$RC"
assert_eq "conf_preserve_ssid_val" "My Home WiFi  " "$VAL"

VAL=$(wap_conf_get_file "$TEST_CONF" "NonProc_WPA_Personal_PSK" "def" 1)
RC=$?
assert_rc "conf_preserve_psk_rc" "0" "$RC"
assert_eq "conf_preserve_psk_val" " lead_and_trail " "$VAL"

VAL=$(wap_conf_get_file "$TEST_CONF" "Wildcard_ESSID" "def" 1)
RC=$?
assert_rc "conf_preserve_nospace_rc" "0" "$RC"
assert_eq "conf_preserve_nospace_val" "NoSpaceAfterEq" "$VAL"

VAL=$(wap_conf_get_file "$TEST_CONF" "EmptyPreserved" "fallback" 1)
RC=$?
assert_rc "conf_preserve_empty_rc" "0" "$RC"
assert_eq "conf_preserve_empty_val" "" "$VAL"

# Missing / empty / unreadable defaults
VAL=$(wap_conf_get_file "$TEST_CONF" "NoSuchKey" "my_default")
RC=$?
assert_rc "conf_missing_rc" "1" "$RC"
assert_eq "conf_missing_default" "my_default" "$VAL"

VAL=$(wap_conf_get_file "$TEST_CONF" "EmptyVal" "empty_default")
RC=$?
assert_rc "conf_empty_rc" "1" "$RC"
assert_eq "conf_empty_default" "empty_default" "$VAL"

VAL=$(wap_conf_get_file "$TMP_DIR/nonexistent.conf" "SpaceKey" "nofile_default")
RC=$?
assert_rc "conf_nofile_rc" "1" "$RC"
assert_eq "conf_nofile_default" "nofile_default" "$VAL"

# ------------------------------------------------------------------
# 3. wap_admin_pass (AdminPassword, ^AdminPassword, Password, ^Password)
# ------------------------------------------------------------------
if [ ! -r /mnt/jffs2/sys.conf ]; then
	if [ -f /tmp/sys.conf ]; then
		SYSCONF_BACKUP="$TMP_DIR/sys.conf.orig"
		cp -p /tmp/sys.conf "$SYSCONF_BACKUP"
	fi
	SYSCONF_TOUCHED=1

	printf 'HostName = WAP610N\nAdminPassword = secret_one%s\n' "$CR" > /tmp/sys.conf
	VAL=$(wap_admin_pass)
	RC=$?
	assert_rc "admin_pass_plain_rc" "0" "$RC"
	assert_eq "admin_pass_plain_val" "secret_one" "$VAL"

	printf '^AdminPassword = secret_caret\n' > /tmp/sys.conf
	VAL=$(wap_admin_pass)
	RC=$?
	assert_rc "admin_pass_caret_rc" "0" "$RC"
	assert_eq "admin_pass_caret_val" "secret_caret" "$VAL"

	printf '%sPassword%s=%ssecret_legacy%s\n' "$TAB" "$TAB" "$TAB" "$CR" > /tmp/sys.conf
	VAL=$(wap_admin_pass)
	RC=$?
	assert_rc "admin_pass_legacy_rc" "0" "$RC"
	assert_eq "admin_pass_legacy_val" "secret_legacy" "$VAL"

	printf '^Password = secret_caret_legacy\n' > /tmp/sys.conf
	VAL=$(wap_admin_pass)
	RC=$?
	assert_rc "admin_pass_caret_legacy_rc" "0" "$RC"
	assert_eq "admin_pass_caret_legacy_val" "secret_caret_legacy" "$VAL"

	printf 'Password = old_pw\n^AdminPassword = new_pw\n' > /tmp/sys.conf
	VAL=$(wap_admin_pass)
	RC=$?
	assert_rc "admin_pass_last_wins_rc" "0" "$RC"
	assert_eq "admin_pass_last_wins_val" "new_pw" "$VAL"

	printf 'HostName = WAP610N\n' > /tmp/sys.conf
	VAL=$(wap_admin_pass)
	RC=$?
	assert_rc "admin_pass_missing_rc" "1" "$RC"
	assert_eq "admin_pass_missing_val" "" "$VAL"

	printf 'AdminUserName = netadmin\n' > /tmp/sys.conf
	VAL=$(wap_admin_user)
	assert_eq "admin_user_custom" "netadmin" "$VAL"

	printf '^AdminUserName = ops\n' > /tmp/sys.conf
	VAL=$(wap_admin_user)
	assert_eq "admin_user_caret" "ops" "$VAL"

	printf 'HostName = WAP610N\n' > /tmp/sys.conf
	VAL=$(wap_admin_user)
	assert_eq "admin_user_default" "admin" "$VAL"

	# Restore immediately after wap_admin_pass tests
	if [ -n "$SYSCONF_BACKUP" ] && [ -f "$SYSCONF_BACKUP" ]; then
		mv -f "$SYSCONF_BACKUP" /tmp/sys.conf
	else
		rm -f /tmp/sys.conf
	fi
	SYSCONF_TOUCHED=0
fi

# ------------------------------------------------------------------
# 4. wap_cgi_check_origin
# ------------------------------------------------------------------
run_origin_check() {
	REQUEST_METHOD="$1" HTTP_HOST="$2" HTTP_ORIGIN="$3" HTTP_REFERER="$4" wap_cgi_check_origin
}

run_origin_check "GET" "192.168.1.245" "http://evil.example.com" ""
assert_rc "origin_get_always_pass" "0" "$?"

run_origin_check "POST" "192.168.1.245" "http://192.168.1.245" ""
assert_rc "origin_post_match_http" "0" "$?"

run_origin_check "POST" "192.168.1.245:8443" "https://192.168.1.245:8443" ""
assert_rc "origin_post_match_https_port" "0" "$?"

run_origin_check "POST" "192.168.1.245" "" "http://192.168.1.245/index.html"
assert_rc "origin_post_match_referer" "0" "$?"

run_origin_check "POST" "192.168.1.245" "" ""
assert_rc "origin_post_empty_headers_pass" "0" "$?"

run_origin_check "POST" "192.168.1.245" "http://evil.example.com" ""
assert_rc "origin_post_cross_origin_fail" "1" "$?"

run_origin_check "POST" "192.168.1.245" "" "https://evil.example.com/csrf.html"
assert_rc "origin_post_cross_referer_fail" "1" "$?"

run_origin_check "POST" "192.168.1.245" "http://192.168.1.245:8080" ""
assert_rc "origin_post_port_mismatch_fail" "1" "$?"

run_origin_check "POST" "192.168.1.245" "http://evil.example.com" "http://192.168.1.245/index.html"
assert_rc "origin_takes_precedence_over_referer" "1" "$?"

run_origin_check "POST" "192.168.1.245" "http://192.168.1.245:80" ""
assert_rc "origin_post_default_port_80_match" "0" "$?"

run_origin_check "POST" "192.168.1.245:80" "http://192.168.1.245" ""
assert_rc "origin_post_host_port_80_match" "0" "$?"

run_origin_check "POST" "192.168.1.245" "null" ""
assert_rc "origin_post_null_reject" "1" "$?"

run_origin_check "POST" "192.168.1.245" "http://192.168.1.245?evil=1" ""
assert_rc "origin_post_query_reject" "1" "$?"

run_origin_check "POST" "192.168.1.245" "http://192.168.1.245#frag" ""
assert_rc "origin_post_frag_reject" "1" "$?"

# ------------------------------------------------------------------
# Summary
# ------------------------------------------------------------------
if [ "$FAIL" -ne 0 ]; then
	printf 'test_wap610n_conf.sh: %d passed, %d FAILED\n' "$PASS" "$FAIL" >&2
	exit 1
fi
printf 'test_wap610n_conf.sh: %d passed, 0 failed\n' "$PASS"
exit 0
