#!/bin/bash
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/common.sh"

PKG="tcpdump"
VER="4.4.0"
TAR="${SRC_CACHE}/tcpdump-${VER}.tar.gz"
SRC="${WORK_DIR}/tcpdump-${VER}"
STAGE="${WORK_DIR}/stage_${PKG}"

download_src "${TAR}" \
	"https://www.tcpdump.org/release/tcpdump-${VER}.tar.gz" \
	"https://sources.buildroot.net/tcpdump/tcpdump-${VER}.tar.gz"

rm -rf "${SRC}" "${STAGE}"
tar -xzf "${TAR}" -C "${WORK_DIR}"
mkdir -p "${STAGE}/sbin"

cd "${SRC}"
./configure \
	--host="${HOST_TRIPLET}" \
	--prefix=/opt \
	--disable-ipv6 \
	--without-crypto \
	--without-smi \
	--disable-smb \
	ac_cv_linux_vers=2 \
	td_cv_buggygetaddrinfo=no \
	CFLAGS="${PKG_CFLAGS}" \
	LDFLAGS="${PKG_LDFLAGS}" \
	LIBS="-lpcap ${ATEXIT_COMPAT_O}"

make -j"${JOBS}"
install -m 755 tcpdump "${STAGE}/sbin/tcpdump"
make_wpk "${PKG}" "${VER}" "libpcap" "Network packet analyzer CLI" "${STAGE}"
