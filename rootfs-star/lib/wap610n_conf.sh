#!/bin/sh
# Shared zero-fork configuration parser & CGI origin helper for Cisco WAP610N
# Strictly POSIX / BusyBox 1.8.1 ash built-ins (no awk/sed/tr/grep forks).

_WAP_CR=$(printf '\r')
_WAP_TAB=$(printf '\t')

wap_trim_ws() {
	_s="$1"
	while :; do
		case "$_s" in
			" "*|${_WAP_TAB}*) _s="${_s#[ ${_WAP_TAB}]}" ;;
			*) break ;;
		esac
	done
	while :; do
		case "$_s" in
			*" "|*${_WAP_TAB}|*${_WAP_CR}) _s="${_s%[ ${_WAP_TAB}${_WAP_CR}]}" ;;
			*) break ;;
		esac
	done
	printf '%s' "$_s"
}

# wap_conf_get_file <file> <key> [default] [preserve_spaces]
# Prints last matching key's value (or default if missing/empty).
wap_conf_get_file() {
	_file="$1"
	_key="$2"
	_def="$3"
	_pres="${4:-0}"
	_found=0
	_val=""
	if [ -r "$_file" ]; then
		while IFS= read -r _line || [ -n "$_line" ]; do
			case "$_line" in
				*=*) ;;
				*) continue ;;
			esac
			_lhs="${_line%%=*}"
			_lhs=$(wap_trim_ws "$_lhs")
			[ "$_lhs" = "$_key" ] || continue
			_rhs="${_line#*=}"
			_rhs="${_rhs%${_WAP_CR}}"
			if [ "$_pres" = "1" ]; then
				_rhs="${_rhs# }"
				_val="$_rhs"
			else
				_val=$(wap_trim_ws "$_rhs")
			fi
			_found=1
		done < "$_file"
	fi
	if [ "$_found" = "1" ] && { [ -n "$_val" ] || [ "$_pres" = "1" ]; }; then
		printf '%s' "$_val"
		return 0
	fi
	printf '%s' "$_def"
	return 1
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
		_out=$(wap_conf_get_file "$_cf" "$_key" "" "$_pres")
		if [ $? -eq 0 ] && { [ -n "$_out" ] || [ "$_pres" = "1" ]; }; then
			printf '%s' "$_out"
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
		_out=$(wap_conf_get_file "$_cf" "$_key" "" 0)
		if [ $? -eq 0 ] && [ -n "$_out" ]; then
			printf '%s' "$_out"
			return 0
		fi
	done
	printf '%s' "$_def"
	return 1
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
				*=*) ;;
				*) continue ;;
			esac
			_lhs=$(wap_trim_ws "${_line%%=*}")
			case "$_lhs" in
				AdminPassword|\^AdminPassword|Password|\^Password)
					_val=$(wap_trim_ws "${_line#*=}")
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
	_src="${HTTP_ORIGIN:-$HTTP_REFERER}"
	[ -n "$_src" ] || return 0
	case "$_src" in
		https://*) _src="${_src#https://}" ;;
		http://*)  _src="${_src#http://}" ;;
	esac
	_src="${_src%%/*}"
	if [ -n "$_src" ] && [ "$_src" != "$HTTP_HOST" ]; then
		return 1
	fi
	return 0
}
