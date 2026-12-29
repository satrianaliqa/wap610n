#!/bin/bash
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/common.sh"

PKG="libpcap"
VER="1.4.0"
TAR="${SRC_CACHE}/libpcap-${VER}.tar.gz"
SRC="${WORK_DIR}/libpcap-${VER}"
STAGE="${WORK_DIR}/stage_${PKG}"

download_src "${TAR}" \
	"https://www.tcpdump.org/release/libpcap-${VER}.tar.gz" \
	"https://sources.buildroot.net/libpcap/libpcap-${VER}.tar.gz"

rm -rf "${SRC}" "${STAGE}"
tar -xzf "${TAR}" -C "${WORK_DIR}"
mkdir -p "${STAGE}/lib"

cd "${SRC}"
./configure \
	--host="${HOST_TRIPLET}" \
	--prefix=/opt \
	--with-pcap=linux \
	--disable-ipv6 \
	--without-libnl \
	--disable-bluetooth \
	--disable-dbus \
	ac_cv_linux_vers=2 \
	CFLAGS="${PKG_CFLAGS}" \
	LDFLAGS="${PKG_LDFLAGS} ${ATEXIT_COMPAT_O}"

make -j"${JOBS}" shared
make DESTDIR="${SYSROOT_OPT%/opt}" install install-shared || make DESTDIR="${SYSROOT_OPT%/opt}" install
make DESTDIR="${WORK_DIR}/inst_${PKG}" install-shared

cp -a "${WORK_DIR}/inst_${PKG}/opt/lib"/libpcap.so* "${STAGE}/lib/"
make_wpk "${PKG}" "${VER}" "" "Packet capture shared library (Linux AF_PACKET)" "${STAGE}"
