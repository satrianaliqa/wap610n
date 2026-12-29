#!/bin/bash
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/common.sh"

PKG="htop"
VER="1.0.3"
TAR="${SRC_CACHE}/htop-${VER}.tar.gz"
SRC="${WORK_DIR}/htop-${VER}"
STAGE="${WORK_DIR}/stage_${PKG}"

download_src "${TAR}" \
	"https://hisham.hm/htop/releases/${VER}/htop-${VER}.tar.gz" \
	"https://sources.buildroot.net/htop/htop-${VER}.tar.gz" \
	"https://fossies.org/linux/misc/old/htop-${VER}.tar.gz"

rm -rf "${SRC}" "${STAGE}"
tar -xzf "${TAR}" -C "${WORK_DIR}"
mkdir -p "${STAGE}/bin"

cd "${SRC}"
# Linux 2.6.16 / uClibc 0.9.29 ARM headers lack SYS_ioprio_get/set
# Preserve Process.h timestamp so make does not invoke ./scripts/MakeHeader.py
sed -i \
	-e 's/syscall(SYS_ioprio_get,[^)]*)/(-1)/g' \
	-e 's/syscall(SYS_ioprio_set,[^)]*)/(-1)/g' \
	Process.c
touch -r Process.c Process.h
./configure \
	--host="${HOST_TRIPLET}" \
	--prefix=/opt \
	--disable-unicode \
	--disable-openvz \
	--disable-vserver \
	--disable-ancient-vserver \
	--disable-taskstats \
	--disable-native-affinity \
	CFLAGS="${PKG_CFLAGS} -I${SYSROOT_OPT}/include/ncurses" \
	LDFLAGS="${PKG_LDFLAGS}" \
	LIBS="-lncurses -lm" \
	ac_cv_file__proc_stat=yes \
	ac_cv_file__proc_meminfo=yes \
	ac_cv_func_malloc_0_nonnull=yes \
	ac_cv_func_realloc_0_nonnull=yes

make -j"${JOBS}"
install -m 755 htop "${STAGE}/bin/htop"
make_wpk "${PKG}" "${VER}" "ncurses" "Interactive process viewer (ARMv4 / uClibc)" "${STAGE}"
