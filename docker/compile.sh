#!/bin/bash
set -e

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$DIR/.." && pwd)"
TARGET_NAME="${1:-WAP610N}"
CURRENT_UID="$(id -u)"
CURRENT_GID="$(id -g)"

if command -v docker >/dev/null 2>&1; then
    CONTAINER_CMD="docker"
elif command -v podman >/dev/null 2>&1; then
    CONTAINER_CMD="podman"
else
    echo "❌ Error: Neither docker nor podman found."
    exit 1
fi

CONTAINER_RUN="$CONTAINER_CMD"
if ! $CONTAINER_CMD info >/dev/null 2>&1 && command -v sudo >/dev/null 2>&1; then
    CONTAINER_RUN="sudo $CONTAINER_CMD"
fi

echo "=========================================================="
echo " 🔨 Ensuring wap610n-builder container image..."
echo "=========================================================="
if ! $CONTAINER_CMD image inspect wap610n-builder >/dev/null 2>&1; then
    "$DIR/build-builder.sh"
else
    echo "✅ Image wap610n-builder already exists."
fi

# Validate prerequisites
echo "Validating prerequisites..."
if [ ! -f "$ROOT_DIR/vendor/mtlk/driver/mtlk.ko" ]; then
    echo "❌ ERROR: vendor/mtlk/driver/mtlk.ko not found"
    exit 1
fi
if [ ! -d "$ROOT_DIR/rootfs-star" ]; then
    echo "❌ ERROR: rootfs-star directory not found"
    exit 1
fi
if [ ! -f "$ROOT_DIR/config/WAP610N_VERSION" ]; then
    echo "❌ ERROR: config/WAP610N_VERSION not found"
    exit 1
fi
mkdir -p "$ROOT_DIR/output"

echo "=========================================================="
echo " 🚀 Starting Full Compilation for $TARGET_NAME in Container"
echo " Workspace: $ROOT_DIR"
echo " Prerequisites: ✅ Validated"
echo "=========================================================="

BUILD_GIT_SHA="${BUILD_GIT_SHA:-$(git -C "$ROOT_DIR" rev-parse --short=7 HEAD 2>/dev/null || echo local)}"
BUILD_GIT_BRANCH="${BUILD_GIT_BRANCH:-$(git -C "$ROOT_DIR" rev-parse --abbrev-ref HEAD 2>/dev/null || echo local)}"

EXTRA_ENV_ARGS=(-e "BUILD_GIT_SHA=${BUILD_GIT_SHA}" -e "BUILD_GIT_BRANCH=${BUILD_GIT_BRANCH}" -e "GITHUB_RUN_NUMBER=${GITHUB_RUN_NUMBER:-}")
for ev in FIRMWARE_VERSION MAJOR MINOR PATCH BUILD SOURCE_DATE_EPOCH; do
    if [ -n "${!ev:-}" ]; then
        EXTRA_ENV_ARGS+=(-e "${ev}=${!ev}")
    fi
done
while IFS='=' read -r ev _; do
    case "$ev" in
        CUSTOM_*)
            if [ -n "${!ev:-}" ]; then
                EXTRA_ENV_ARGS+=(-e "${ev}=${!ev}")
            fi
            ;;
    esac
done < <(env)

$CONTAINER_RUN run --rm \
    --privileged \
    -e TARGET_NAME="$TARGET_NAME" \
    -e CURRENT_UID="$CURRENT_UID" \
    -e CURRENT_GID="$CURRENT_GID" \
    "${EXTRA_ENV_ARGS[@]}" \
    -v "$ROOT_DIR:/workspace:z" \
    -w /workspace \
    wap610n-builder /workspace/docker/container-build.sh

echo ""
echo "Firmware artifacts generated:"
ls -lh "$ROOT_DIR/output"/ 2>/dev/null || echo "  (output directory not found)"

if [ -f "$ROOT_DIR/docker/verify-firmware.sh" ] && [ -f "$ROOT_DIR/output/bootpImage" ]; then
    echo ""
    echo "Running firmware audit..."
    "$DIR/verify-firmware.sh"
else
    echo "⚠️  Warning: verify-firmware.sh or bootpImage not found, skipping audit"
fi
