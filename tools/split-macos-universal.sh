#!/usr/bin/env bash
# Turn a built macOS Universal app into separate amd64 and aarch64 DMGs.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
APP="${1:-$ROOT/build/macos-universal/HachiShifterNext_artefacts/Release/HachiShifter Next.app}"
DIST_DIR="${HACHI_DIST_DIR:-$ROOT/dist}"
VERSION="${HACHI_DISPLAY_VERSION:-dev}"
MIN_MACOS="${HACHI_MACOS_MIN_VERSION:-13.3}"

if [[ "$(uname -s)" != "Darwin" ]]; then
    echo "split-macos-universal.sh must run on macOS." >&2
    exit 1
fi
if [[ ! -d "$APP" || ! -x "$APP/Contents/MacOS/HachiShifter Next" ]]; then
    echo "Application bundle is missing or incomplete: $APP" >&2
    exit 1
fi

for arch in amd64 aarch64; do
    case "$arch" in
        amd64) lipo_arch=x86_64 ;;
        aarch64) lipo_arch=arm64 ;;
    esac
    work="$(mktemp -d "${TMPDIR:-/tmp}/hachi-macos-thin.XXXXXX")"
    trap 'if [[ -n "${work:-}" && -d "$work" ]]; then rm -rf "$work"; fi' EXIT
    ditto "$APP" "$work/HachiShifter Next.app"
    thin_app="$work/HachiShifter Next.app"
    for binary in "$thin_app/Contents/MacOS/HachiShifter Next" "$thin_app/Contents/MacOS/libonnxruntime.1.22.0.dylib"; do
        if [[ ! -f "$binary" ]]; then continue; fi
        lipo -thin "$lipo_arch" "$binary" -output "$binary.thin"
        chmod u+w "$binary"
        mv "$binary.thin" "$binary"
        chmod +x "$binary"
    done
    HACHI_PACKAGE_ARCH="$arch" \
    HACHI_MACOS_MIN_VERSION="$MIN_MACOS" \
    HACHI_DIST_DIR="$DIST_DIR" \
    HACHI_DISPLAY_VERSION="$VERSION" \
        "$ROOT/tools/package-macos-dmg.sh" "$thin_app"
    rm -rf "$work"
    work=""
done
