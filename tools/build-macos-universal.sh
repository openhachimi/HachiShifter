#!/usr/bin/env bash
# Build a macOS application (universal, amd64, or aarch64) and its DMG.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SOURCE_DIR="$ROOT/juce"
BUILD_DIR="${HACHI_MACOS_BUILD_DIR:-$ROOT/build/macos-universal}"
JOBS="${HACHI_JOBS:-$(sysctl -n hw.ncpu 2>/dev/null || echo 4)}"
MIN_MACOS="${HACHI_MACOS_MIN_VERSION:-13.3}"
ARCHITECTURES="${HACHI_MACOS_ARCHITECTURES:-arm64;x86_64}"

if [[ "$(uname -s)" != "Darwin" ]]; then
    echo "build-macos-universal.sh must run on macOS." >&2
    exit 1
fi
case "$ARCHITECTURES" in
    arm64\;x86_64|x86_64\;arm64) PACKAGE_ARCH=universal ;;
    x86_64|amd64) ARCHITECTURES=x86_64; PACKAGE_ARCH=amd64 ;;
    arm64|aarch64) ARCHITECTURES=arm64; PACKAGE_ARCH=aarch64 ;;
    *) echo "Unsupported macOS architecture list: $ARCHITECTURES" >&2; exit 1 ;;
esac

configure=(
    -S "$SOURCE_DIR" -B "$BUILD_DIR" -G "Unix Makefiles"
    -DCMAKE_BUILD_TYPE=Release
    -DCMAKE_OSX_ARCHITECTURES="$ARCHITECTURES"
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$MIN_MACOS"
    -DHACHI_DISPLAY_VERSION="${HACHI_DISPLAY_VERSION:-dev}"
    -DHACHI_ENABLE_ONNX_ANALYSIS=ON
)
if [[ -n "${HACHI_FETCHCONTENT_BASE_DIR:-}" ]]; then
    configure+=("-DFETCHCONTENT_BASE_DIR=$HACHI_FETCHCONTENT_BASE_DIR")
fi
if [[ -n "${HACHI_ONNXRUNTIME_SOURCE_DIR:-}" ]]; then
    configure+=("-DFETCHCONTENT_SOURCE_DIR_ONNXRUNTIME=$HACHI_ONNXRUNTIME_SOURCE_DIR")
fi
if [[ -n "${HACHI_JUCE_SOURCE_DIR:-}" ]]; then
    configure+=("-DFETCHCONTENT_SOURCE_DIR_JUCE=$HACHI_JUCE_SOURCE_DIR")
fi
if [[ -n "${HACHI_YAML_CPP_SOURCE_DIR:-}" ]]; then
    configure+=("-DFETCHCONTENT_SOURCE_DIR_YAML_CPP=$HACHI_YAML_CPP_SOURCE_DIR")
fi

cmake "${configure[@]}"
cmake --build "$BUILD_DIR" --target HachiShifterNext --parallel "$JOBS"

APP="$BUILD_DIR/HachiShifterNext_artefacts/Release/HachiShifter Next.app"
if [[ ! -d "$APP" ]]; then
    echo "Expected app bundle not found: $APP" >&2
    exit 1
fi

export HACHI_MACOS_MIN_VERSION="$MIN_MACOS"
export HACHI_PACKAGE_ARCH="${HACHI_PACKAGE_ARCH:-$PACKAGE_ARCH}"
"$ROOT/tools/package-macos-dmg.sh" "$APP"
