#!/bin/bash
# Deterministically assemble the WAP610N single-file WebUI bundle from webui/
# Zero external dependencies (pure bash + POSIX coreutils).
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
WEBUI_DIR="$ROOT_DIR/webui"
TEMPLATE_FILE="$WEBUI_DIR/template.html"
CSS_FILE="$WEBUI_DIR/style.css"
JS_DIR="$WEBUI_DIR/js"
OUT_FILE="$ROOT_DIR/rootfs-star/root/mtlk/web/index.html"

CHECK_MODE=0

usage() {
    cat <<'EOF'
Usage: build-webui.sh [--check] [-h|--help]

Assemble webui/template.html, webui/style.css, and sorted webui/js/*.js
into rootfs-star/root/mtlk/web/index.html.

Options:
  --check     Verify rootfs-star/root/mtlk/web/index.html matches webui/
              without modifying it (exits 0 if in sync, 1 if out of date).
  -h, --help  Show this help message.
EOF
}

while [ "$#" -gt 0 ]; do
    case "$1" in
        --check)
            CHECK_MODE=1
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            printf 'ERROR: unknown option: %s\n' "$1" >&2
            usage >&2
            exit 2
            ;;
    esac
    shift
done

for required in "$TEMPLATE_FILE" "$CSS_FILE"; do
    if [ ! -f "$required" ]; then
        printf 'ERROR: missing required source file: %s\n' "${required#"$ROOT_DIR"/}" >&2
        exit 1
    fi
done

if [ ! -d "$JS_DIR" ]; then
    printf 'ERROR: missing JS source directory: %s\n' "${JS_DIR#"$ROOT_DIR"/}" >&2
    exit 1
fi

JS_FILES=()
while IFS= read -r js_file; do
    [ -n "$js_file" ] && JS_FILES+=("$js_file")
done < <(LC_ALL=C find "$JS_DIR" -maxdepth 1 -type f -name '*.js' | LC_ALL=C sort)

if [ "${#JS_FILES[@]}" -eq 0 ]; then
    printf 'ERROR: no .js modules found under %s\n' "${JS_DIR#"$ROOT_DIR"/}" >&2
    exit 1
fi

TMP_OUT="$(mktemp "${TMPDIR:-/tmp}/wap610n-webui.XXXXXX")"
cleanup() {
    rm -f "$TMP_OUT"
}
trap cleanup EXIT INT TERM

emit_file_nl() {
    local file="$1"
    cat "$file"
    if [ -s "$file" ] && [ "$(tail -c 1 "$file" | wc -l)" -eq 0 ]; then
        printf '\n'
    fi
}

assemble() {
    local found_css=0
    local found_js=0
    local eof_no_nl=0
    local first=1
    local line=""
    local js=""

    while IFS= read -r line || { [ -n "$line" ] && eof_no_nl=1; }; do
        case "$line" in
            '/*__WEBUI_CSS__*/')
                emit_file_nl "$CSS_FILE"
                found_css=1
                ;;
            '/*__WEBUI_JS__*/')
                first=1
                for js in "${JS_FILES[@]}"; do
                    if [ "$first" -eq 0 ]; then
                        printf '\n'
                    fi
                    emit_file_nl "$js"
                    first=0
                done
                found_js=1
                ;;
            *)
                if [ "$eof_no_nl" -eq 1 ]; then
                    printf '%s' "$line"
                else
                    printf '%s\n' "$line"
                fi
                ;;
        esac
        if [ "$eof_no_nl" -eq 1 ]; then
            break
        fi
    done < "$TEMPLATE_FILE"

    if [ "$found_css" -ne 1 ]; then
        printf 'ERROR: placeholder /*__WEBUI_CSS__*/ not found in webui/template.html\n' >&2
        return 1
    fi
    if [ "$found_js" -ne 1 ]; then
        printf 'ERROR: placeholder /*__WEBUI_JS__*/ not found in webui/template.html\n' >&2
        return 1
    fi
}

assemble > "$TMP_OUT"
BYTES="$(wc -c < "$TMP_OUT" | tr -d ' ')"

if [ "$CHECK_MODE" -eq 1 ]; then
    if [ ! -f "$OUT_FILE" ]; then
        printf 'FAIL: rootfs-star/root/mtlk/web/index.html is missing. Run ./devscripts/build-webui.sh\n' >&2
        exit 1
    fi
    if cmp -s "$TMP_OUT" "$OUT_FILE"; then
        printf 'OK: rootfs-star/root/mtlk/web/index.html is in sync with webui/ (%s bytes, %d JS modules)\n' \
            "$BYTES" "${#JS_FILES[@]}"
        exit 0
    else
        printf 'FAIL: rootfs-star/root/mtlk/web/index.html is out of date with webui/.\n' >&2
        printf 'Run ./devscripts/build-webui.sh to regenerate it.\n' >&2
        exit 1
    fi
fi

mkdir -p "$(dirname "$OUT_FILE")"
cp "$TMP_OUT" "$OUT_FILE"
chmod 0644 "$OUT_FILE"
printf 'Built rootfs-star/root/mtlk/web/index.html (%s bytes from %d JS modules)\n' \
    "$BYTES" "${#JS_FILES[@]}"
