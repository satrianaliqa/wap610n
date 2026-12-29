#!/bin/sh
# Shared zero-fork configuration parser & CGI origin helper for Cisco WAP610N
# Strictly POSIX / BusyBox 1.8.1 ash built-ins (NO subshell forks inside loops).

_WAP_CR=$(printf '\r')
_WAP_TAB=$(printf '\t')

# Internal zero-fork trim: trims $1 into $_WAP_T without spawning a subshell.
_wap_trim_into() {
	_WAP_T="$1"
	while :; do
		case "$_WAP_T" in
			" "*|${_WAP_TAB}*) _WAP_T="${_WAP_T#[ ${_WAP_TAB}]}" ;;
			*) break ;;
		esac
	done
	while :; do
		case "$_WAP_T" in
			*" "|*${_WAP_TAB}|*${_WAP_CR}) _WAP_T="${_WAP_T%[ ${_WAP_TAB}${_WAP_CR}]}" ;;
			*) break ;;
		esac
	done
}

wap_trim_ws() {
	_wap_trim_into "$1"
	printf '%s' "$_WAP_T"
}

# Internal zero-fork lookup: sets _WAP_V and returns 0 if found, 1 otherwise.
_wap_conf_get_file_into() {
	_file="$1"
	_key="$2"
	_def="$3"
	_pres="${4:-0}"
	_found=0
	_WAP_V=""
	if [ -r "$_file" ]; then
		while IFS= read -r _line || [ -n "$_line" ]; do
			case "$_line" in
				*=*) ;;
				*) continue ;;
			esac
			_lhs="${_line%%=*}"
			case "$_lhs" in
				*"$_key"*) ;;
				*) continue ;;
			esac
			_wap_trim_into "$_lhs"
			[ "$_WAP_T" = "$_key" ] || continue
			_rhs="${_line#*=}"
			_rhs="${_rhs%${_WAP_CR}}"
			if [ "$_pres" = "1" ]; then
				_rhs="${_rhs# }"
				_WAP_V="$_rhs"
			else
				_wap_trim_into "$_rhs"
				_WAP_V="$_WAP_T"
			fi
			_found=1
		done < "$_file"
	fi
	if [ "$_found" = "1" ] && { [ -n "$_WAP_V" ] || [ "$_pres" = "1" ]; }; then
		return 0
	fi
	_WAP_V="$_def"
	return 1
}

# wap_conf_get_file <file> <key> [default] [preserve_spaces]
# Prints last matching key's value (or default if missing/empty).
wap_conf_get_file() {
	_wap_conf_get_file_into "$1" "$2" "$3" "${4:-0}"
	_rc=$?
	printf '%s' "$_WAP_V"
	return $_rc
}

# wap_conf_get_newest <filename> <key> [default]
# Checks newest of /mnt/jffs2/<filename> vs /tmp/<filename>, then fallbacks.
wap_conf_get_newest() {
	_fname="$1"
	_key="$2"
	_def="$3"
	_pres=0
	case "$_key" in
		NonProc_ESSID|Wildcard_ESSID|NonProc_WPA_Personal_PSK) _pres=1 ;;
	esac
	_f1="/mnt/jffs2/$_fname"
	_f2="/tmp/$_fname"
	if [ -f "$_f2" ] && { [ ! -f "$_f1" ] || [ "$_f2" -nt "$_f1" ]; }; then
		_f1="/tmp/$_fname"
		_f2="/mnt/jffs2/$_fname"
	fi
	for _cf in "$_f1" "$_f2" "/etc/$_fname" "/root/mtlk/etc/$_fname"; do
		[ -r "$_cf" ] || continue
		if _wap_conf_get_file_into "$_cf" "$_key" "" "$_pres" && { [ -n "$_WAP_V" ] || [ "$_pres" = "1" ]; }; then
			printf '%s' "$_WAP_V"
			return 0
		fi
	done
	printf '%s' "$_def"
	return 1
}

# wap_sysconf_get <key> [default] [order: jffs_first|newest]
wap_sysconf_get() {
	_key="$1"
	_def="$2"
	_order="${3:-jffs_first}"
	if [ "$_order" = "newest" ] && [ -f /tmp/sys.conf ] && [ -f /mnt/jffs2/sys.conf ] && [ /tmp/sys.conf -nt /mnt/jffs2/sys.conf ]; then
		_files="/tmp/sys.conf /mnt/jffs2/sys.conf /etc/sys.conf /root/mtlk/etc/sys.conf"
	else
		_files="/mnt/jffs2/sys.conf /tmp/sys.conf /etc/sys.conf /root/mtlk/etc/sys.conf"
	fi
	for _cf in $_files; do
		[ -r "$_cf" ] || continue
		if _wap_conf_get_file_into "$_cf" "$_key" "" 0 && [ -n "$_WAP_V" ]; then
			printf '%s' "$_WAP_V"
			return 0
		fi
	done
	printf '%s' "$_def"
	return 1
}

# wap_admin_user
# Reads AdminUserName / ^AdminUserName from sys.conf, defaulting to "admin".
wap_admin_user() {
	for _cf in /mnt/jffs2/sys.conf /tmp/sys.conf /etc/sys.conf /root/mtlk/etc/sys.conf; do
		[ -r "$_cf" ] || continue
		_found=0
		_val=""
		while IFS= read -r _line || [ -n "$_line" ]; do
			case "$_line" in
				*AdminUserName*=*) ;;
				*) continue ;;
			esac
			_wap_trim_into "${_line%%=*}"
			case "$_WAP_T" in
				AdminUserName|\^AdminUserName)
					_wap_trim_into "${_line#*=}"
					_val="$_WAP_T"
					_found=1
					;;
			esac
		done < "$_cf"
		if [ "$_found" = "1" ] && [ -n "$_val" ]; then
			printf '%s' "$_val"
			return 0
		fi
	done
	printf 'admin'
	return 0
}

# wap_admin_pass
# Reads AdminPassword / ^AdminPassword / Password / ^Password from sys.conf.
wap_admin_pass() {
	for _cf in /mnt/jffs2/sys.conf /tmp/sys.conf /etc/sys.conf /root/mtlk/etc/sys.conf; do
		[ -r "$_cf" ] || continue
		_found=0
		_val=""
		while IFS= read -r _line || [ -n "$_line" ]; do
			case "$_line" in
				*Password*=*) ;;
				*) continue ;;
			esac
			_wap_trim_into "${_line%%=*}"
			case "$_WAP_T" in
				AdminPassword|\^AdminPassword|Password|\^Password)
					_wap_trim_into "${_line#*=}"
					_val="$_WAP_T"
					_found=1
					;;
			esac
		done < "$_cf"
		if [ "$_found" = "1" ] && [ -n "$_val" ]; then
			printf '%s' "$_val"
			return 0
		fi
	done
	return 1
}

# wap_cgi_check_origin
# Pure-POSIX Same-Origin check for state-changing POST requests (BusyBox 1.8.1 safe).
wap_cgi_check_origin() {
	[ "$REQUEST_METHOD" = "POST" ] || return 0
	[ -n "$HTTP_HOST" ] || return 0
	if [ -n "$HTTP_ORIGIN" ]; then
		_src="$HTTP_ORIGIN"
		[ "$_src" = "null" ] && return 1
		case "$_src" in
			https://*) _src="${_src#https://}" ;;
			http://*)  _src="${_src#http://}" ;;
			*) return 1 ;;
		esac
		case "$_src" in
			*/*|*\?*|*#*) return 1 ;;
		esac
	elif [ -n "$HTTP_REFERER" ]; then
		_src="$HTTP_REFERER"
		case "$_src" in
			https://*) _src="${_src#https://}" ;;
			http://*)  _src="${_src#http://}" ;;
			*) return 1 ;;
		esac
		_src="${_src%%/*}"
		_src="${_src%%\?*}"
		_src="${_src%%#*}"
	else
		return 0
	fi
	_host="$HTTP_HOST"
	_src="${_src%:80}"
	_host="${_host%:80}"
	if [ -z "$_src" ] || [ "$_src" != "$_host" ]; then
		return 1
	fi
	return 0
}
