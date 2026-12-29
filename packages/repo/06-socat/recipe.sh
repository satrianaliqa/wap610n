#!/bin/bash
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/common.sh"

PKG="socat"
VER="1.7.3.4"
TAR="${SRC_CACHE}/socat-${VER}.tar.gz"
SRC="${WORK_DIR}/socat-${VER}"
STAGE="${WORK_DIR}/stage_${PKG}"

download_src "${TAR}" \
	"http://www.dest-unreach.org/socat/download/socat-${VER}.tar.gz" \
	"https://sources.buildroot.net/socat/socat-${VER}.tar.gz"

rm -rf "${SRC}" "${STAGE}"
tar -xzf "${TAR}" -C "${WORK_DIR}"
mkdir -p "${STAGE}/bin"

cd "${SRC}"
./configure \
	--host="${HOST_TRIPLET}" \
	--prefix=/opt \
	--disable-openssl \
	--disable-ip6 \
	--disable-readline \
	--disable-fips \
	--disable-libwrap \
	CFLAGS="${PKG_CFLAGS}" \
	LDFLAGS="${PKG_LDFLAGS}" \
	LIBS="${ATEXIT_COMPAT_O}" \
	ac_cv_have_z_modifier=no \
	ac_cv_lib_rt_clock_gettime=no \
	ac_cv_search_clock_gettime=no \
	ac_cv_func_clock_gettime=no \
	sc_cv_termios_ispeed=no \
	ac_cv_ispeed_offset=-1

# Router /lib does not ship librt.so.0
sed -i 's/[[:space:]]-lrt\b//g' Makefile
make -j"${JOBS}" socat
install -m 755 socat "${STAGE}/bin/socat"
make_wpk "${PKG}" "${VER}" "" "Multipurpose bidirectional byte-stream relay (TCP/UDP/serial)" "${STAGE}"
