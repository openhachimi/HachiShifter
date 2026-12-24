#!/usr/bin/env bash
# Build the Linux x86_64 application and wrap it in an AppImage.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${HACHI_LINUX_BUILD_DIR:-$ROOT/build/linux-x64}"
JOBS="${HACHI_JOBS:-$(nproc 2>/dev/null || echo 4)}"

if [[ "$(uname -s)" != "Linux" || "$(uname -m)" != "x86_64" ]]; then
    echo "build-linux-appimage.sh requires x86_64 Linux." >&2
    exit 1
fi

configure=(
    -S "$ROOT" -B "$BUILD_DIR" -G Ninja
    -DCMAKE_BUILD_TYPE=Release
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

APP="$BUILD_DIR/HachiShifterNext_artefacts/Release/HachiShifter Next"
if [[ ! -x "$APP" ]]; then
    echo "Expected executable not found: $APP" >&2
    exit 1
fi
"$ROOT/tools/package-linux-appimage.sh" "$APP"
