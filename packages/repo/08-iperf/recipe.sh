#!/bin/bash
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/common.sh"

PKG="iperf"
VER="2.0.5"
TAR="${SRC_CACHE}/iperf-${VER}.tar.gz"
SRC="${WORK_DIR}/iperf-${VER}"
STAGE="${WORK_DIR}/stage_${PKG}"

download_src "${TAR}" \
	"https://sources.buildroot.net/iperf/iperf-${VER}.tar.gz" \
	"https://downloads.sourceforge.net/project/iperf/iperf-${VER}.tar.gz"

rm -rf "${SRC}" "${STAGE}"
tar -xzf "${TAR}" -C "${WORK_DIR}"
mkdir -p "${STAGE}/bin"

cd "${SRC}"
./configure \
	--host="${HOST_TRIPLET}" \
	--prefix=/opt \
	--disable-ipv6 \
	--disable-threads \
	CFLAGS="${PKG_CFLAGS}" \
	CXXFLAGS="${PKG_CFLAGS}" \
	LDFLAGS="${PKG_LDFLAGS}" \
	ac_cv_func_malloc_0_nonnull=yes \
	ac_cv_func_realloc_0_nonnull=yes

# Router libuClibc-0.9.29.so exports on_exit (not atexit); link shared PIC compat shim
sed -i "s|^iperf_LDADD = |iperf_LDADD = ${ATEXIT_COMPAT_O} |" src/Makefile

make -j"${JOBS}"
install -m 755 src/iperf "${STAGE}/bin/iperf"
make_wpk "${PKG}" "${VER}" "" "TCP/UDP network throughput benchmark tool" "${STAGE}"
