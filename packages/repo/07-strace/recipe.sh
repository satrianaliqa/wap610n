#!/bin/bash
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/common.sh"

PKG="strace"
VER="4.5.20"
TAR="${SRC_CACHE}/strace-${VER}.tar.bz2"
SRC="${WORK_DIR}/strace-${VER}"
STAGE="${WORK_DIR}/stage_${PKG}"

download_src "${TAR}" \
	"https://sources.buildroot.net/strace/strace-${VER}.tar.bz2" \
	"https://downloads.sourceforge.net/project/strace/strace/${VER}/strace-${VER}.tar.bz2"

rm -rf "${SRC}" "${STAGE}"
tar -xjf "${TAR}" -C "${WORK_DIR}"
mkdir -p "${STAGE}/bin"

cd "${SRC}"
./configure \
	--host="${HOST_TRIPLET}" \
	--prefix=/opt \
	CFLAGS="${PKG_CFLAGS}" \
	LDFLAGS="${PKG_LDFLAGS}"

make -j"${JOBS}" strace
install -m 755 strace "${STAGE}/bin/strace"
make_wpk "${PKG}" "${VER}" "" "System call tracer for debugging Linux processes" "${STAGE}"
