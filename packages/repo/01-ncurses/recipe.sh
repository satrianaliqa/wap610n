#!/bin/bash
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/common.sh"

PKG="ncurses"
VER="5.9"
TAR="${SRC_CACHE}/ncurses-${VER}.tar.gz"
SRC="${WORK_DIR}/ncurses-${VER}"
STAGE="${WORK_DIR}/stage_${PKG}"

download_src "${TAR}" \
	"https://ftp.gnu.org/gnu/ncurses/ncurses-${VER}.tar.gz" \
	"https://ftpmirror.gnu.org/ncurses/ncurses-${VER}.tar.gz"

rm -rf "${SRC}" "${STAGE}"
tar -xzf "${TAR}" -C "${WORK_DIR}"
mkdir -p "${STAGE}"

cd "${SRC}"
./configure \
	--host="${HOST_TRIPLET}" \
	--prefix=/opt \
	--with-build-cc=gcc \
	--with-shared \
	--without-normal \
	--without-debug \
	--without-cxx \
	--without-cxx-binding \
	--without-ada \
	--without-manpages \
	--without-tests \
	--without-progs \
	--disable-widec \
	--with-termlib=no \
	--disable-nls \
	--disable-db-install \
	--with-default-terminfo-dir=/opt/share/terminfo \
	--with-terminfo-dirs=/opt/share/terminfo \
	CFLAGS="${PKG_CFLAGS}" \
	LDFLAGS="${PKG_LDFLAGS}" \
	ac_cv_header_locale_h=no

make -j"${JOBS}"
make DESTDIR="${SYSROOT_OPT%/opt}" install
make DESTDIR="${WORK_DIR}/inst_${PKG}" install

mkdir -p "${STAGE}/lib" "${STAGE}/share/terminfo"
cp -a "${WORK_DIR}/inst_${PKG}/opt/lib"/libncurses.so* "${STAGE}/lib/"
# Keep only commonly used terminal definitions to save tmpfs RAM
for ti in x/xterm x/xterm-256color v/vt100 v/vt102 l/linux s/screen a/ansi d/dumb r/rxvt; do
	src_ti="${WORK_DIR}/inst_${PKG}/opt/share/terminfo/${ti}"
	if [ -f "${src_ti}" ]; then
		mkdir -p "${STAGE}/share/terminfo/$(dirname "${ti}")"
		cp -a "${src_ti}" "${STAGE}/share/terminfo/${ti}"
	fi
done

make_wpk "${PKG}" "${VER}" "" "Shared ncurses terminal UI library + compact terminfo" "${STAGE}"
