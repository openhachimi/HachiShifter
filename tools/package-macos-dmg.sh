#!/usr/bin/env bash
# Package an already-built macOS .app as a checksum-verified DMG.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
APP="${1:-$ROOT/build/macos-universal/HachiShifterNext_artefacts/Release/HachiShifter Next.app}"
DIST_DIR="${HACHI_DIST_DIR:-$ROOT/dist}"
VERSION="${HACHI_DISPLAY_VERSION:-dev}"
MIN_MACOS="${HACHI_MACOS_MIN_VERSION:-13.3}"
IDENTITY="${HACHI_CODESIGN_IDENTITY:--}"
ARCH_KIND="${HACHI_PACKAGE_ARCH:-universal}"
DMGBUILD_PYTHON="${HACHI_DMGBUILD_PYTHON:-python3}"
DMG_BACKGROUND="${HACHI_DMG_BACKGROUND:-$ROOT/resources/dmg/background.png}"
case "$ARCH_KIND" in
    universal|amd64|aarch64) ;;
    *) echo "Unsupported macOS package architecture: $ARCH_KIND" >&2; exit 1 ;;
esac
OUTPUT_NAME="HachiShifter-Next-${VERSION}-macOS-${ARCH_KIND}.dmg"
OUTPUT="$DIST_DIR/$OUTPUT_NAME"

if [[ "$(uname -s)" != "Darwin" ]]; then
    echo "Package-macos-dmg.sh must run on macOS." >&2
    exit 1
fi
for tool in codesign hdiutil lipo otool plutil ditto; do
    command -v "$tool" >/dev/null || { echo "Missing required tool: $tool" >&2; exit 1; }
done
if ! "$DMGBUILD_PYTHON" -c 'import dmgbuild' >/dev/null 2>&1; then
    echo "dmgbuild is required. Install tools/requirements-dmg.txt with $DMGBUILD_PYTHON -m pip." >&2
    exit 1
fi
if [[ ! -f "$DMG_BACKGROUND" ]]; then
    echo "DMG background is missing: $DMG_BACKGROUND" >&2
    exit 1
fi
if [[ ! -d "$APP" || ! -x "$APP/Contents/MacOS/HachiShifter Next" ]]; then
    echo "Application bundle is missing or incomplete: $APP" >&2
    exit 1
fi

check_app_architecture() {
    local file="$1" archs
    archs="$(lipo -archs "$file")"
    case "$ARCH_KIND" in
        universal)
            [[ " $archs " == *" arm64 "* && " $archs " == *" x86_64 "* ]] ||
                { echo "Expected arm64 and x86_64 slices: $file ($archs)" >&2; exit 1; }
            ;;
        amd64)
            [[ "$archs" == "x86_64" ]] ||
                { echo "Expected an x86_64-only app: $file ($archs)" >&2; exit 1; }
            ;;
        aarch64)
            [[ "$archs" == "arm64" ]] ||
                { echo "Expected an arm64-only app: $file ($archs)" >&2; exit 1; }
            ;;
    esac
}

check_dependency_architecture() {
    local file="$1" archs
    archs="$(lipo -archs "$file")"
    case "$ARCH_KIND" in
        universal)
            [[ " $archs " == *" arm64 "* && " $archs " == *" x86_64 "* ]] ||
                { echo "Expected arm64 and x86_64 dependency slices: $file ($archs)" >&2; exit 1; }
            ;;
        amd64)
            [[ " $archs " == *" x86_64 "* ]] ||
                { echo "Dependency has no x86_64 slice: $file ($archs)" >&2; exit 1; }
            ;;
        aarch64)
            [[ " $archs " == *" arm64 "* ]] ||
                { echo "Dependency has no arm64 slice: $file ($archs)" >&2; exit 1; }
            ;;
    esac
}

check_app_architecture "$APP/Contents/MacOS/HachiShifter Next"
ONNX_LIBRARY="$APP/Contents/MacOS/libonnxruntime.1.22.0.dylib"
if [[ -f "$ONNX_LIBRARY" ]]; then check_dependency_architecture "$ONNX_LIBRARY"; fi

mkdir -p "$DIST_DIR"
STAGE="$(mktemp -d "${TMPDIR:-/tmp}/hachi-dmg.XXXXXX")"
MOUNT=""
cleanup() {
    if [[ -n "$MOUNT" && -d "$MOUNT" ]]; then
        hdiutil detach "$MOUNT" >/dev/null 2>&1 || true
        rmdir "$MOUNT" 2>/dev/null || true
    fi
    if [[ -n "${STAGE:-}" && -d "$STAGE" ]]; then rm -rf "$STAGE"; fi
}
trap cleanup EXIT

ditto "$APP" "$STAGE/HachiShifter Next.app"
plutil -replace LSMinimumSystemVersion -string "$MIN_MACOS" "$STAGE/HachiShifter Next.app/Contents/Info.plist"
plutil -replace LSApplicationCategoryType -string "public.app-category.music" "$STAGE/HachiShifter Next.app/Contents/Info.plist"

# Ship the project and third-party notices beside the app. The application is
# self-contained, so these notices do not alter its signed resource envelope.
mkdir -p "$STAGE/licenses"
cp "$ROOT/LICENSE" "$STAGE/licenses/HachiShifter-LICENSE"
if [[ -d "$ROOT/docs/licenses" ]]; then ditto "$ROOT/docs/licenses" "$STAGE/licenses/docs"; fi
if [[ -d "$ROOT/third_party" ]]; then
    (cd "$ROOT" && find third_party -type f \( -iname 'LICENSE*' -o -iname 'COPYING*' -o -iname 'NOTICE*' \)) |
        while IFS= read -r relative; do
            mkdir -p "$STAGE/licenses/$(dirname "$relative")"
            cp "$ROOT/$relative" "$STAGE/licenses/$relative"
        done
fi
if [[ -n "${HACHI_ONNX_SOURCE_DIR:-}" && -d "$HACHI_ONNX_SOURCE_DIR" ]]; then
    mkdir -p "$STAGE/licenses/onnxruntime"
    for name in LICENSE ThirdPartyNotices.txt; do
        if [[ -f "$HACHI_ONNX_SOURCE_DIR/$name" ]]; then cp "$HACHI_ONNX_SOURCE_DIR/$name" "$STAGE/licenses/onnxruntime/$name"; fi
    done
fi

cat > "$STAGE/BUILD-INFO.txt" <<INFO
HachiShifter Next ${VERSION}
Platform: macOS ${ARCH_KIND}
Minimum macOS: ${MIN_MACOS}
ONNX Runtime: 1.22.0 (CPU, Universal2)
Standalone app package with translation resources and DiffSinger adapter scripts.
Model weights, Python runtimes and voicebanks are not included.
INFO

if [[ "$IDENTITY" == "-" ]]; then
    codesign --force --deep --sign - "$STAGE/HachiShifter Next.app"
else
    codesign --force --deep --options runtime --timestamp --sign "$IDENTITY" "$STAGE/HachiShifter Next.app"
fi
codesign --verify --deep --strict --verbose=2 "$STAGE/HachiShifter Next.app"

# Verify the copied app rather than relying only on the build-tree artifact.
check_app_architecture "$STAGE/HachiShifter Next.app/Contents/MacOS/HachiShifter Next"
if [[ -f "$STAGE/HachiShifter Next.app/Contents/MacOS/libonnxruntime.1.22.0.dylib" ]]; then
    check_dependency_architecture "$STAGE/HachiShifter Next.app/Contents/MacOS/libonnxruntime.1.22.0.dylib"
fi

rm -f "$OUTPUT"
HACHI_DMG_STAGE="$STAGE" \
HACHI_DMG_BACKGROUND="$DMG_BACKGROUND" \
HACHI_DMG_VOLUME_ICON="$STAGE/HachiShifter Next.app/Contents/Resources/Icon.icns" \
    "$DMGBUILD_PYTHON" -m dmgbuild \
        -s "$ROOT/tools/dmgbuild_settings.py" \
        "HachiShifter Next" "$OUTPUT"
hdiutil verify "$OUTPUT" >/dev/null

# Mount and verify the delivered artifact. This does not launch the app.
MOUNT="$(mktemp -d "${TMPDIR:-/tmp}/hachi-dmg-mount.XXXXXX")"
hdiutil attach -readonly -nobrowse -noautoopen -mountpoint "$MOUNT" "$OUTPUT" >/dev/null
test -x "$MOUNT/HachiShifter Next.app/Contents/MacOS/HachiShifter Next"
test -L "$MOUNT/Applications"
test -f "$MOUNT/.DS_Store"
test -f "$MOUNT/.background.tiff"
check_app_architecture "$MOUNT/HachiShifter Next.app/Contents/MacOS/HachiShifter Next"
codesign --verify --deep --strict "$MOUNT/HachiShifter Next.app"
hdiutil detach "$MOUNT" >/dev/null
rmdir "$MOUNT"
MOUNT=""

(cd "$DIST_DIR" && shasum -a 256 "$OUTPUT_NAME" > "$OUTPUT_NAME.sha256")
printf 'DMG: %s\nSHA256: %s\n' "$OUTPUT" "$(cut -d' ' -f1 "$OUTPUT.sha256")"
