#!/bin/sh
# End-to-end unit tests for rootfs-star/bin/wpkg using a mock file:// repo.
set -eu

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WPKG="$REPO_ROOT/rootfs-star/bin/wpkg"

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT INT TERM

PASS=0
FAIL=0
ok() { PASS=$((PASS + 1)); }
bad() { echo "FAIL: $1" >&2; FAIL=$((FAIL + 1)); }

MOCK_REPO="$TMP/repo"
OPT_DIR="$TMP/opt"
PERSIST_DIR="$TMP/jffs2/wpkg"
LOCK_FILE="$TMP/wpkg.lock"
USER_CONF="$TMP/jffs2/wpkg.conf"
mkdir -p "$MOCK_REPO" "$OPT_DIR" "$PERSIST_DIR"

export WPKG_REPO_URL="file://$MOCK_REPO"
export WPKG_OPT_DIR="$OPT_DIR"
export WPKG_PERSIST_DIR="$PERSIST_DIR"
export WPKG_LOCK="$LOCK_FILE"
export WPKG_USER_CONF="$USER_CONF"
export WPKG_MIN_FREE_KB="0"

build_mock_pkg() {
	_name="$1"
	_ver="$2"
	_deps="$3"
	_desc="$4"
	_bin_content="$5"

	_stage="$TMP/stage_$_name"
	_pkgdir="$TMP/pkg_$_name"
	rm -rf "$_stage" "$_pkgdir"
	mkdir -p "$_stage/bin" "$_pkgdir"
	printf '%s\n' "$_bin_content" > "$_stage/bin/$_name"
	chmod 755 "$_stage/bin/$_name"

	(cd "$_stage" && tar -czf "$_pkgdir/data.tar.gz" .)
	_inst_kb=$(du -sk "$_stage" | awk '{print $1}')
	cat > "$_pkgdir/CONTROL" <<EOF
Package: $_name
Version: $_ver
Depends: $_deps
Installed-Size: ${_inst_kb:-1}
Description: $_desc
EOF
	_fn="${_name}_${_ver}_arm-uclibc.wpk"
	(cd "$_pkgdir" && tar -czf "$MOCK_REPO/$_fn" CONTROL data.tar.gz)
	_sz=$(wc -c < "$MOCK_REPO/$_fn" | tr -d ' ')
	_md5=$(md5sum "$MOCK_REPO/$_fn" | awk '{print $1}')
	_sha=$(sha256sum "$MOCK_REPO/$_fn" | awk '{print $1}')
	cat >> "$MOCK_REPO/PACKAGES.index" <<EOF
Package: $_name
Version: $_ver
Depends: $_deps
Filename: $_fn
Size: $_sz
Installed-Size: ${_inst_kb:-1}
MD5: $_md5
SHA256: $_sha
Description: $_desc

EOF
}

build_mock_pkg "libdemo" "1.0.0" "" "Demo shared library" "#!/bin/sh
echo libdemo-ok"
build_mock_pkg "appdemo" "1.2.0" "libdemo" "Demo app depending on libdemo" "#!/bin/sh
echo appdemo-ok"

# 1. --help exits 0
if /bin/sh "$WPKG" --help >/dev/null 2>&1; then ok; else bad "wpkg --help failed"; fi

# 2. update fetches PACKAGES.index
if /bin/sh "$WPKG" update >/dev/null 2>&1; then ok; else bad "wpkg update failed"; fi

# 3. list & search & info
if /bin/sh "$WPKG" list | grep -q 'appdemo'; then ok; else bad "wpkg list missing appdemo"; fi
if /bin/sh "$WPKG" search libdemo | grep -q 'libdemo'; then ok; else bad "wpkg search failed"; fi
if /bin/sh "$WPKG" info appdemo | grep -q 'Depends: libdemo'; then ok; else bad "wpkg info missing Depends"; fi

# 4. install appdemo resolves dependency libdemo automatically
if /bin/sh "$WPKG" install appdemo >/dev/null 2>&1 && \
   [ -x "$OPT_DIR/bin/libdemo" ] && [ -x "$OPT_DIR/bin/appdemo" ]; then
	ok
else
	bad "wpkg install dep resolution failed"
fi

# 5. auto.list saved appdemo
if grep -qxF "appdemo" "$PERSIST_DIR/auto.list" 2>/dev/null; then ok; else bad "auto.list missing appdemo"; fi

# 6. remove libdemo refused while appdemo depends on it
if /bin/sh "$WPKG" remove libdemo >/dev/null 2>&1; then
	bad "wpkg remove libdemo should fail due to reverse dep"
else
	ok
fi

# 7. remove appdemo then libdemo cleanly
if /bin/sh "$WPKG" remove appdemo >/dev/null 2>&1 && \
   [ ! -e "$OPT_DIR/bin/appdemo" ] && \
   /bin/sh "$WPKG" remove libdemo >/dev/null 2>&1 && \
   [ ! -e "$OPT_DIR/bin/libdemo" ]; then
	ok
else
	bad "wpkg remove clean failed"
fi

# 8. MD5/SHA256 tamper rejection
cp "$MOCK_REPO/libdemo_1.0.0_arm-uclibc.wpk" "$MOCK_REPO/libdemo_1.0.0_arm-uclibc.wpk.bak"
printf 'corrupt' >> "$MOCK_REPO/libdemo_1.0.0_arm-uclibc.wpk"
if /bin/sh "$WPKG" install libdemo >/dev/null 2>&1; then
	bad "wpkg should reject tampered .wpk"
else
	ok
fi
mv -f "$MOCK_REPO/libdemo_1.0.0_arm-uclibc.wpk.bak" "$MOCK_REPO/libdemo_1.0.0_arm-uclibc.wpk"

# 9. Re-install cleanly & check status --json validity
/bin/sh "$WPKG" install appdemo >/dev/null 2>&1 || bad "reinstall failed"
JSON_OUT="$(/bin/sh "$WPKG" status --json)"
if command -v python3 >/dev/null 2>&1; then
	if printf '%s' "$JSON_OUT" | python3 -c 'import json,sys; d=json.load(sys.stdin); assert d["index_count"]==2; assert any(x["name"]=="appdemo" for x in d["installed"]); assert len(d["available"])==2'; then
		ok
	else
		bad "wpkg status --json invalid: $JSON_OUT"
	fi
else
	ok
fi

# 10. set-repo validation rejects invalid scheme
if /bin/sh "$WPKG" set-repo "ftp://bad.example" 1 >/dev/null 2>&1; then
	bad "set-repo should reject ftp://"
else
	ok
fi
if /bin/sh "$WPKG" set-repo "https://example.com/pkg" 1 >/dev/null 2>&1 && \
   grep -q 'REPO_URL="https://example.com/pkg"' "$USER_CONF"; then
	ok
else
	bad "set-repo valid https failed"
fi

if [ "$FAIL" -ne 0 ]; then
	echo "test_wpkg.sh: $PASS passed, $FAIL failed" >&2
	exit 1
fi
echo "test_wpkg.sh: $PASS passed, 0 failed"
