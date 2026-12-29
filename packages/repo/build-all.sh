#!/bin/bash
# Build all WAP610N wpkg packages into output/packages/ + PACKAGES.index
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export REPO_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"
source "${SCRIPT_DIR}/common.sh"

rm -rf "${OUT_DIR}" "${WORK_DIR}" "${SYSROOT_OPT}"
mkdir -p "${OUT_DIR}" "${WORK_DIR}" "${SYSROOT_OPT}/include" "${SYSROOT_OPT}/lib"
: > "${INDEX_FILE}"

echo "============================================================"
echo " Building WAP610N wpkg Package Repository (ARMv4 / uClibc)"
echo " Output: ${OUT_DIR}"
echo "============================================================"

BUILT=0
FAILED=""
for recipe in "${SCRIPT_DIR}"/*/recipe.sh; do
	[ -f "${recipe}" ] || continue
	pkg_name="$(basename "$(dirname "${recipe}")")"
	echo ""
	echo ">>> [${pkg_name}]"
	if bash "${recipe}"; then
		BUILT=$((BUILT + 1))
	else
		echo "ERROR: recipe ${pkg_name} failed!" >&2
		FAILED="${FAILED} ${pkg_name}"
	fi
done

echo ""
echo "============================================================"
echo " Built ${BUILT} package(s). Failed: ${FAILED:-none}"
ls -lh "${OUT_DIR}"
echo "============================================================"

if [ -n "${FAILED}" ]; then
	exit 1
fi
