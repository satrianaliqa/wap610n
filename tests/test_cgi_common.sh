#!/bin/sh
# POSIX /bin/sh unit test suite for rootfs-star/root/mtlk/web/cgi-bin/lib/common.sh
# Exercises BusyBox 1.8.1 tr-hyphen regression, JSON escaping, is_ipv4, url_decode, set_conf_kv.

set -f

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
ROOT_DIR=$(cd "$SCRIPT_DIR/.." && pwd)
CONF_LIB="$ROOT_DIR/rootfs-star/lib/wap610n_conf.sh"
COMMON_LIB="$ROOT_DIR/rootfs-star/root/mtlk/web/cgi-bin/lib/common.sh"

# shellcheck source=../rootfs-star/lib/wap610n_conf.sh
. "$CONF_LIB"
# shellcheck source=../rootfs-star/root/mtlk/web/cgi-bin/lib/common.sh
. "$COMMON_LIB"

TMP_DIR=$(mktemp -d)
trap 'rm -rf "$TMP_DIR"' EXIT INT TERM

PASS=0
FAIL=0

assert_eq() {
	_name="$1"; _expected="$2"; _actual="$3"
	if [ "$_actual" = "$_expected" ]; then
		PASS=$((PASS + 1))
	else
		FAIL=$((FAIL + 1))
		printf '  FAIL [%s]: expected [%s], got [%s]\n' "$_name" "$_expected" "$_actual" >&2
	fi
}

assert_rc() {
	_name="$1"; _expected="$2"; _actual="$3"
	if [ "$_actual" = "$_expected" ]; then
		PASS=$((PASS + 1))
	else
		FAIL=$((FAIL + 1))
		printf '  FAIL [%s]: expected rc=%s, got rc=%s\n' "$_name" "$_expected" "$_actual" >&2
	fi
}

# 1. json_esc and jstr preserve hyphens and escape quotes/backslashes/tabs/control chars
assert_eq "json_esc_hyphen" "ssh-ed25519 user-host-1" "$(printf '%s' 'ssh-ed25519 user-host-1' | json_esc)"
assert_eq "json_esc_quotes_bs" 'a\"b\\c' "$(printf '%s' 'a"b\c' | json_esc)"
TAB=$(printf '\t')
assert_eq "json_esc_tab" 'a\tb' "$(printf 'a%sb' "$TAB" | json_esc)"
CTRL=$(printf '\001\007')
assert_eq "json_esc_ctrl_strip" 'ab-cd' "$(printf 'a%sb-c%sd' "$CTRL" "$CTRL" | json_esc)"
assert_eq "jstr_hyphen_fast" "wap610n-2.4GHz" "$(jstr 'wap610n-2.4GHz')"
assert_eq "jstr_hyphen_quoted" 'my-ap \"1\"' "$(jstr 'my-ap "1"')"

# 2. is_ipv4 (valid, leading zeros, loopback, multicast, malformed, multiline)
is_ipv4 "192.168.1.1"; assert_rc "ipv4_valid_lan" "0" "$?"
is_ipv4 "10.0.0.254"; assert_rc "ipv4_valid_10" "0" "$?"
is_ipv4 "010.0.0.1"; assert_rc "ipv4_reject_leading_zero_first" "1" "$?"
is_ipv4 "192.168.01.1"; assert_rc "ipv4_reject_leading_zero_mid" "1" "$?"
is_ipv4 "192.168.1.00"; assert_rc "ipv4_reject_double_zero" "1" "$?"
is_ipv4 "127.0.0.1"; assert_rc "ipv4_reject_loopback" "1" "$?"
is_ipv4 "224.0.0.1"; assert_rc "ipv4_reject_multicast" "1" "$?"
is_ipv4 "0.0.0.0"; assert_rc "ipv4_reject_zero" "1" "$?"
is_ipv4 "256.1.1.1"; assert_rc "ipv4_reject_overflow" "1" "$?"
is_ipv4 "1.2.3"; assert_rc "ipv4_reject_short" "1" "$?"
is_ipv4 "1.2.3.4.5"; assert_rc "ipv4_reject_long" "1" "$?"
NL=$(printf '\n')
is_ipv4 "192.168.1.1${NL}evil"; assert_rc "ipv4_reject_multiline" "1" "$?"

# 3. url_decode
assert_eq "urldec_plain" "hello-world" "$(url_decode 'hello-world')"
assert_eq "urldec_plus_pct" "my home wifi & 2.4GHz!" "$(url_decode 'my+home+wifi+%26+2.4GHz%21')"
assert_eq "urldec_bad_pct" "100%ZZ" "$(url_decode '100%ZZ')"

# 4. is_netmask
is_netmask "255.255.255.0"; assert_rc "mask_24" "0" "$?"
is_netmask "255.255.0.0"; assert_rc "mask_16" "0" "$?"
is_netmask "255.0.255.0"; assert_rc "mask_noncontig" "1" "$?"
is_netmask "255.255.255.255"; assert_rc "mask_32_reject" "1" "$?"

# 5. set_conf_kv
CONF="$TMP_DIR/sys.conf"
printf 'HostName = old\nKeepMe = yes\n' > "$CONF"
set_conf_kv "$CONF" "HostName" "wap610n-test"
assert_rc "set_conf_kv_update_rc" "0" "$?"
assert_eq "set_conf_kv_update_val" "wap610n-test" "$(wap_conf_get_file "$CONF" "HostName" "")"
assert_eq "set_conf_kv_keep" "yes" "$(wap_conf_get_file "$CONF" "KeepMe" "")"
set_conf_kv "$CONF" "NewKey" "abc=123"
assert_eq "set_conf_kv_add" "abc=123" "$(wap_conf_get_file "$CONF" "NewKey" "")"

if [ "$FAIL" -ne 0 ]; then
	printf 'test_cgi_common.sh: %d passed, %d FAILED\n' "$PASS" "$FAIL" >&2
	exit 1
fi
printf 'test_cgi_common.sh: %d passed, 0 failed\n' "$PASS"
exit 0
