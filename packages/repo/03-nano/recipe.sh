#!/bin/bash
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/common.sh"

PKG="nano"
VER="2.2.6"
TAR="${SRC_CACHE}/nano-${VER}.tar.gz"
SRC="${WORK_DIR}/nano-${VER}"
STAGE="${WORK_DIR}/stage_${PKG}"

download_src "${TAR}" \
	"https://ftp.gnu.org/gnu/nano/nano-${VER}.tar.gz" \
	"https://ftpmirror.gnu.org/nano/nano-${VER}.tar.gz" \
	"https://sources.buildroot.net/nano/nano-${VER}.tar.gz"

rm -rf "${SRC}" "${STAGE}"
tar -xzf "${TAR}" -C "${WORK_DIR}"
mkdir -p "${STAGE}/bin"

cd "${SRC}"
./configure \
	--host="${HOST_TRIPLET}" \
	--prefix=/opt \
	--enable-tiny \
	--disable-nls \
	--disable-utf8 \
	--disable-speller \
	--disable-wrapping \
	--disable-color \
	--disable-mouse \
	CFLAGS="${PKG_CFLAGS} -I${SYSROOT_OPT}/include/ncurses" \
	LDFLAGS="${PKG_LDFLAGS}" \
	NCURSES_CFLAGS="-I${SYSROOT_OPT}/include -I${SYSROOT_OPT}/include/ncurses" \
	NCURSES_LIBS="-L${SYSROOT_OPT}/lib -lncurses" \
	ac_cv_header_ncurses_h=yes

make -j"${JOBS}"
install -m 755 src/nano "${STAGE}/bin/nano"
make_wpk "${PKG}" "${VER}" "ncurses" "Lightweight terminal text editor (nano tiny)" "${STAGE}"
