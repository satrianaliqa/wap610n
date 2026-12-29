#!/bin/bash
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/common.sh"

[ "${FETCH_ONLY:-0}" = "1" ] && exit 0

PKG="upnpd"
VER="1.0.0"
STAGE="${WORK_DIR}/stage_${PKG}"

rm -rf "${STAGE}"
mkdir -p "${STAGE}/sbin" "${STAGE}/share/licenses"
install -m 755 "${REPO_ROOT}/apps/mtlk_vb_upnpd/upnpd" "${STAGE}/sbin/upnpd"
[ -f "${REPO_ROOT}/apps/mtlk_vb_upnpd/upnpd.LICENSE" ] && \
	install -m 644 "${REPO_ROOT}/apps/mtlk_vb_upnpd/upnpd.LICENSE" "${STAGE}/share/licenses/upnpd.LICENSE"

make_wpk "${PKG}" "${VER}" "" "Optional UPnP daemon (moved out of base firmware)" "${STAGE}"
