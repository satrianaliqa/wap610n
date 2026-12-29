#!/bin/sh
# POSIX /bin/sh unit test suite for devscripts/count_version.sh

set -e

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
ROOT_DIR=$(cd "$SCRIPT_DIR/.." && pwd)
COUNT_SH="$ROOT_DIR/devscripts/count_version.sh"

TMP_DIR=$(mktemp -d)
trap 'rm -rf "$TMP_DIR"' EXIT INT TERM

mkdir -p "$TMP_DIR/config" "$TMP_DIR/output"
cp "$ROOT_DIR/config/WAP610N_VERSION" "$TMP_DIR/config/WAP610N_VERSION"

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

# 1. Deterministic output with SOURCE_DATE_EPOCH + explicit overrides
ROOTDIR="$TMP_DIR" \
	MAJOR=3 MINOR=1 PATCH=04 BUILD=77 \
	BUILD_GIT_SHA=deadbeef1234 BUILD_GIT_BRANCH=feat/test \
	SOURCE_DATE_EPOCH=1700000000 \
	sh "$COUNT_SH" WAP610N >/dev/null

CONF="$TMP_DIR/output/.config_WAP610N"
assert_eq "major" "3" "$(grep '^FIRMWARE_MAJOR=' "$CONF" | cut -d= -f2)"
assert_eq "minor" "1" "$(grep '^FIRMWARE_MINOR=' "$CONF" | cut -d= -f2)"
assert_eq "patch" "04" "$(grep '^FIRMWARE_PATCH=' "$CONF" | cut -d= -f2)"
assert_eq "build" "77" "$(grep '^FIRMWARE_BUILD=' "$CONF" | cut -d= -f2)"
assert_eq "sha_trunc_7" '"deadbee"' "$(grep '^BUILD_GIT_SHA=' "$CONF" | cut -d= -f2)"
assert_eq "branch_norm" '"feat-test"' "$(grep '^BUILD_GIT_BRANCH=' "$CONF" | cut -d= -f2)"
assert_eq "fw_ver" '"3.1.04"' "$(grep '^FIRMWARE_VERSION=' "$CONF" | cut -d= -f2)"
assert_eq "fw_filename" '"WAP610N_v3.1.04_b77_deadbee.bin"' "$(grep '^FIRMWARE_FILENAME=' "$CONF" | cut -d= -f2)"
assert_eq "epoch_date" '"3.1.04 (feat-test / git-deadbee build 77), Nov 14, 2023"' "$(grep '^ProjectFirmwareVersionDate=' "$CONF" | cut -d= -f2)"

# 2. FIRMWARE_VERSION override syncs MAJOR/MINOR/PATCH
ROOTDIR="$TMP_DIR" \
	FIRMWARE_VERSION=4.2.09 GITHUB_RUN_NUMBER=123 BUILD=auto \
	BUILD_GIT_SHA=abc1234 BUILD_GIT_BRANCH=testing \
	SOURCE_DATE_EPOCH=1700000000 \
	sh "$COUNT_SH" WAP610N >/dev/null

assert_eq "sync_major" "4" "$(grep '^FIRMWARE_MAJOR=' "$CONF" | cut -d= -f2)"
assert_eq "sync_minor" "2" "$(grep '^FIRMWARE_MINOR=' "$CONF" | cut -d= -f2)"
assert_eq "sync_patch" "09" "$(grep '^FIRMWARE_PATCH=' "$CONF" | cut -d= -f2)"
assert_eq "ci_run_num" "123" "$(grep '^FIRMWARE_BUILD=' "$CONF" | cut -d= -f2)"

if [ "$FAIL" -ne 0 ]; then
	printf 'test_versioning.sh: %d passed, %d FAILED\n' "$PASS" "$FAIL" >&2
	exit 1
fi
printf 'test_versioning.sh: %d passed, 0 failed\n' "$PASS"
exit 0
