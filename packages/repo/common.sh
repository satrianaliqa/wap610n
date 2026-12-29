#!/bin/bash
# Shared helpers for WAP610N wpkg cross-compiled package recipes (ARMv4 / uClibc / GCC 3.4.6)
set -euo pipefail

REPO_ROOT="${REPO_ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)}"
TOOLCHAIN_BIN="${REPO_ROOT}/tools/arm-uclibc-3.4.6/bin"
export PATH="${TOOLCHAIN_BIN}:${PATH}"

CROSS_PREFIX="arm-linux-uclibc"
HOST_TRIPLET="arm-linux"
CC="${CROSS_PREFIX}-gcc"
CXX="${CROSS_PREFIX}-g++"
AR="${CROSS_PREFIX}-ar"
RANLIB="${CROSS_PREFIX}-ranlib"
STRIP="${CROSS_PREFIX}-strip"
export CC CXX AR RANLIB STRIP

SYSROOT_OPT="${SYSROOT_OPT:-/tmp/wpkg-sysroot/opt}"
WORK_DIR="${WORK_DIR:-/tmp/wpkg-build}"
SRC_CACHE="${SRC_CACHE:-/tmp/wpkg-src}"
OUT_DIR="${OUT_DIR:-${REPO_ROOT}/output/packages}"
INDEX_FILE="${OUT_DIR}/PACKAGES.index"

PKG_CFLAGS="-Os -march=armv4 -msoft-float -I${SYSROOT_OPT}/include"
PKG_LDFLAGS="-L${SYSROOT_OPT}/lib -Wl,-rpath,/opt/lib -Wl,-rpath-link,${SYSROOT_OPT}/lib"
JOBS="$(nproc 2>/dev/null || echo 2)"

mkdir -p "${SYSROOT_OPT}/include" "${SYSROOT_OPT}/lib" "${WORK_DIR}" "${SRC_CACHE}" "${OUT_DIR}"

# Router libuClibc-0.9.29.so exports on_exit (not atexit); build a shared PIC compat object once
ATEXIT_COMPAT_O="${WORK_DIR}/atexit_compat.o"
if [ "${FETCH_ONLY:-0}" != "1" ] && [ -x "${TOOLCHAIN_BIN}/${CC}" ] && [ ! -f "${ATEXIT_COMPAT_O}" ]; then
	cat > "${WORK_DIR}/atexit_compat.c" <<'EOF'
extern int on_exit(void (*fn)(int, void *), void *arg);
int atexit(void (*fn)(void))
{
	return on_exit((void (*)(int, void *))fn, (void *)0);
}
EOF
	"${CC}" -Os -march=armv4 -msoft-float -fPIC -c "${WORK_DIR}/atexit_compat.c" -o "${ATEXIT_COMPAT_O}"
fi

download_src() {
	local out="$1"
	shift
	if [ -s "${out}" ]; then
		if [ "${FETCH_ONLY:-0}" = "1" ]; then
			exit 0
		fi
		return 0
	fi
	local url
	for url in "$@"; do
		echo "  [dl] ${url}"
		if command -v curl >/dev/null 2>&1; then
			if curl -fsSL --retry 2 --connect-timeout 15 --max-time 120 -o "${out}.tmp" "${url}"; then
				mv -f "${out}.tmp" "${out}"
				if [ "${FETCH_ONLY:-0}" = "1" ]; then
					exit 0
				fi
				return 0
			fi
		elif command -v wget >/dev/null 2>&1; then
			if wget -q -T 60 -O "${out}.tmp" "${url}"; then
				mv -f "${out}.tmp" "${out}"
				if [ "${FETCH_ONLY:-0}" = "1" ]; then
					exit 0
				fi
				return 0
			fi
		fi
		rm -f "${out}.tmp"
	done
	echo "ERROR: Failed to download ${out} from any mirror" >&2
	return 1
}

strip_stage_elfs() {
	local stage="$1"
	find "${stage}" -type f | while IFS= read -r f; do
		if file "${f}" 2>/dev/null | grep -q 'ELF .* ARM'; then
			"${STRIP}" --strip-unneeded "${f}" 2>/dev/null || "${STRIP}" "${f}" 2>/dev/null || true
		fi
	done
}

verify_stage_abi() {
	local stage="$1"
	local fail=0
	local f needed lib
	while IFS= read -r f; do
		file "${f}" 2>/dev/null | grep -q 'ELF .* ARM' || continue
		needed="$("${CROSS_PREFIX}-readelf" -d "${f}" 2>/dev/null | sed -n 's/.*Shared library: \[\(.*\)\].*/\1/p')"
		for lib in ${needed}; do
			case "${lib}" in
				libcrypto.so.0.9.8|libssl.so.0.9.8) continue ;;
			esac
			if [ ! -e "${REPO_ROOT}/rootfs-star/lib/${lib}" ] && [ ! -e "${SYSROOT_OPT}/lib/${lib}" ]; then
				echo "ABI ERROR: ${f} requires missing library '${lib}' (not in rootfs-star/lib or /opt/lib)" >&2
				fail=1
			fi
		done
		if "${CROSS_PREFIX}-nm" -D -u "${f}" 2>/dev/null | grep -Eq '^[[:space:]]*U[[:space:]]+atexit$'; then
			echo "ABI ERROR: ${f} has undefined symbol 'atexit' (absent from router libuClibc-0.9.29.so)" >&2
			fail=1
		fi
	done < <(find "${stage}" -type f)
	if [ "${fail}" -ne 0 ]; then
		return 1
	fi
}

make_wpk() {
	local pkg="$1"
	local ver="$2"
	local deps="$3"
	local desc="$4"
	local stage="$5"
	local pkg_tmp="${WORK_DIR}/pack_${pkg}"
	local fn="${pkg}_${ver}_arm-uclibc.wpk"

	strip_stage_elfs "${stage}"
	verify_stage_abi "${stage}"
	rm -rf "${pkg_tmp}"
	mkdir -p "${pkg_tmp}"

	local inst_kb
	inst_kb="$(du -sk "${stage}" | awk '{print $1}')"
	[ -n "${inst_kb}" ] && [ "${inst_kb}" -gt 0 ] 2>/dev/null || inst_kb=1

	(cd "${stage}" && tar -czf "${pkg_tmp}/data.tar.gz" .)

	cat > "${pkg_tmp}/CONTROL" <<EOF
Package: ${pkg}
Version: ${ver}
Depends: ${deps}
Installed-Size: ${inst_kb}
Architecture: arm-uclibc
Description: ${desc}
EOF

	(cd "${pkg_tmp}" && tar -czf "${OUT_DIR}/${fn}" CONTROL data.tar.gz)

	local sz md5 sha
	sz="$(wc -c < "${OUT_DIR}/${fn}" | tr -d ' ')"
	md5="$(md5sum "${OUT_DIR}/${fn}" | awk '{print $1}')"
	sha="$(sha256sum "${OUT_DIR}/${fn}" | awk '{print $1}')"

	cat >> "${INDEX_FILE}" <<EOF
Package: ${pkg}
Version: ${ver}
Depends: ${deps}
Filename: ${fn}
Size: ${sz}
Installed-Size: ${inst_kb}
MD5: ${md5}
SHA256: ${sha}
Description: ${desc}

EOF
	rm -rf "${pkg_tmp}"
	echo "  [wpk] ${fn} (${sz} B, installed ${inst_kb} KB)"
}
