#!/bin/bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "${SCRIPT_DIR}/../common.sh"

[ "${FETCH_ONLY:-0}" = "1" ] && exit 0

PKG="http-serve"
VER="1.0.0"
STAGE="${WORK_DIR}/stage_${PKG}"

rm -rf "${STAGE}"
mkdir -p "${STAGE}/bin"

"${CC}" -Os -std=gnu89 -Wall -mlittle-endian -march=armv4 -msoft-float \
	-o "${STAGE}/bin/http-serve" "${SCRIPT_DIR}/http_serve.c"

make_wpk "${PKG}" "${VER}" "" "Tiny static HTTP/1.0 file server (directory listing)" "${STAGE}"
