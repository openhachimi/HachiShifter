#!/usr/bin/env bash
# Package an already-built Linux x86_64 app as a self-contained AppImage.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
APP_BIN="${1:-$ROOT/build/linux-x64/HachiShifterNext_artefacts/Release/HachiShifter Next}"
DIST_DIR="${HACHI_DIST_DIR:-$ROOT/dist}"
VERSION="${HACHI_DISPLAY_VERSION:-dev}"
OUTPUT_NAME="HachiShifter-Next-${VERSION}-Linux-x86_64.AppImage"
OUTPUT="$DIST_DIR/$OUTPUT_NAME"
APPIMAGETOOL="${APPIMAGETOOL:-$(command -v appimagetool 2>/dev/null || true)}"

if [[ "$(uname -s)" != "Linux" || "$(uname -m)" != "x86_64" ]]; then
    echo "package-linux-appimage.sh requires x86_64 Linux." >&2
    exit 1
fi
for tool in patchelf ldd readelf file; do
    command -v "$tool" >/dev/null || { echo "Missing required tool: $tool" >&2; exit 1; }
done
if [[ ! -x "$APP_BIN" || ! -f "$APP_BIN" ]]; then
    echo "Application executable is missing: $APP_BIN" >&2
    exit 1
fi
if [[ -z "$APPIMAGETOOL" || ! -x "$APPIMAGETOOL" ]]; then
    echo "Set APPIMAGETOOL to an executable appimagetool." >&2
    exit 1
fi
if [[ "$(file -b "$APP_BIN")" != *"ELF 64-bit LSB"* || "$(file -b "$APP_BIN")" != *"x86-64"* ]]; then
    echo "Expected an x86-64 ELF executable: $APP_BIN" >&2
    exit 1
fi

APP_DIR="$(dirname "$APP_BIN")"
STAGE="$(mktemp -d "${TMPDIR:-/tmp}/hachi-appimage.XXXXXX")"
cleanup() { if [[ -n "${STAGE:-}" && -d "$STAGE" ]]; then rm -rf "$STAGE"; fi; }
trap cleanup EXIT

chmod 0755 "$STAGE"
mkdir -p "$STAGE/lib" "$STAGE/licenses"
cp -L "$APP_BIN" "$STAGE/HachiShifterNext"
cp -L "$APP_DIR/libonnxruntime.so.1" "$STAGE/lib/libonnxruntime.so.1"
for resource in lang engines; do
    if [[ ! -d "$APP_DIR/$resource" ]]; then
        echo "Missing runtime resource directory: $APP_DIR/$resource" >&2
        exit 1
    fi
    cp -a "$APP_DIR/$resource" "$STAGE/$resource"
done
cp "$ROOT/resources/icon.png" "$STAGE/hachishifter.png"

cp "$ROOT/LICENSE" "$STAGE/licenses/HachiShifter-LICENSE"
if [[ -d "$ROOT/docs/licenses" ]]; then cp -a "$ROOT/docs/licenses" "$STAGE/licenses/docs"; fi
if [[ -d "$ROOT/third_party" ]]; then
    (cd "$ROOT" && find third_party -type f \( -iname 'LICENSE*' -o -iname 'COPYING*' -o -iname 'NOTICE*' \)) |
        while IFS= read -r relative; do
            mkdir -p "$STAGE/licenses/$(dirname "$relative")"
            cp "$ROOT/$relative" "$STAGE/licenses/$relative"
        done
fi

cat > "$STAGE/HachiShifterNext.desktop" <<'DESKTOP'
[Desktop Entry]
Type=Application
Name=HachiShifter Next
Comment=Singing voice editor and synthesizer
Exec=HachiShifterNext
Icon=hachishifter
Terminal=false
Categories=AudioVideo;Audio;Music;
StartupWMClass=HachiShifterNext
DESKTOP

cat > "$STAGE/AppRun" <<'APPRUN'
#!/bin/sh
set -eu
if [ -n "${APPDIR:-}" ]; then
    HERE=$APPDIR
else
    HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
fi
# Use the bundled loader explicitly. The NixOS build's ELF interpreter points
# into the build-time store, which is not present on a normal Linux system.
exec "$HERE/lib/ld-linux-x86-64.so.2" --library-path "$HERE/lib" "$HERE/HachiShifterNext" "$@"
APPRUN
chmod +x "$STAGE/AppRun" "$STAGE/HachiShifterNext"

EXTRA_DIRS="${HACHI_LINUX_EXTRA_LIBRARY_DIRS:-}"
DEP_LD_LIBRARY_PATH="$STAGE/lib${EXTRA_DIRS:+:$EXTRA_DIRS}"

# Copy a shared library using the SONAME name the loader asks for.
copy_library() {
    local source="$1" name
    name="$(basename "$source")"
    if [[ ! -e "$STAGE/lib/$name" ]]; then cp -L "$source" "$STAGE/lib/$name"; fi
}

# Resolve an ELF's direct/transitive dependencies with ldd. Missing entries are
# fatal: an AppImage that silently relies on the build host is not a package.
resolve_dependencies() {
    local source="$1" line path
    while IFS= read -r line; do
        if [[ "$line" == *"not found"* ]]; then
            echo "Unresolved runtime dependency for $source: $line" >&2
            exit 1
        fi
        case "$line" in
            *"=>"*)
                path="$(printf '%s\n' "$line" | awk '{print $3}')"
                if [[ -n "$path" && -e "$path" ]]; then
                    case "$path" in
                        "$APP_DIR"/*) ;;
                        *) copy_library "$path" ;;
                    esac
                fi
                ;;
        esac
    done < <(LD_LIBRARY_PATH="$DEP_LD_LIBRARY_PATH" ldd "$source")
}

resolve_dependencies "$STAGE/HachiShifterNext"

# JUCE opens these libraries at runtime via dlopen, so they do not appear in
# ldd for the main executable. Extra directories let NixOS/other non-FHS build
# environments supply their resolved paths without baking in host defaults.
for name in libX11.so.6 libXext.so.6 libXcursor.so.1 libXinerama.so.1 \
            libXrender.so.1 libXrandr.so.2 libXfixes.so.3 libXi.so.6 \
            libXxf86vm.so.1 libXss.so.1 libGL.so.1; do
    for directory in ${EXTRA_DIRS//:/ }; do
        if [[ -e "$directory/$name" ]]; then
            copy_library "$directory/$name"
            resolve_dependencies "$STAGE/lib/$name"
            break
        fi
    done
done

# Bundle the dynamic loader and its private NSS helpers so the ELF can be
# started directly by the AppRun loader command above.
LOADER="$(patchelf --print-interpreter "$APP_BIN")"
if [[ -n "$LOADER" && -e "$LOADER" ]]; then
    LOADER_DEST="$STAGE/lib/ld-linux-x86-64.so.2"
    if [[ ! -e "$LOADER_DEST" ]]; then cp -L "$LOADER" "$LOADER_DEST"; fi
    chmod u+w "$LOADER_DEST"
    LOADER_DIR="$(dirname "$(readlink -f "$LOADER")")"
    for helper in "$LOADER_DIR"/libnss_*.so*; do
        if [[ -e "$helper" ]]; then copy_library "$helper"; fi
    done
fi

patchelf --set-rpath '$ORIGIN/lib' "$STAGE/HachiShifterNext"
patchelf --set-rpath '$ORIGIN' "$STAGE/lib/libonnxruntime.so.1"

if [[ -n "${HACHI_ONNX_SOURCE_DIR:-}" && -d "$HACHI_ONNX_SOURCE_DIR" ]]; then
    mkdir -p "$STAGE/licenses/onnxruntime"
    for notice in LICENSE ThirdPartyNotices.txt; do
        if [[ -f "$HACHI_ONNX_SOURCE_DIR/$notice" ]]; then cp "$HACHI_ONNX_SOURCE_DIR/$notice" "$STAGE/licenses/onnxruntime/$notice"; fi
    done
fi

cat > "$STAGE/BUILD-INFO.txt" <<INFO
HachiShifter Next ${VERSION}
Platform: Linux x86_64
ONNX Runtime: 1.22.0 (CPU, x86_64)
Standalone AppImage with translation resources and DiffSinger adapter scripts.
Model weights, Python runtimes and voicebanks are not included.
INFO

mkdir -p "$DIST_DIR"
tool_args=(--no-appstream)
if [[ -n "${APPIMAGE_RUNTIME_FILE:-}" ]]; then
    tool_args+=(--runtime-file "$APPIMAGE_RUNTIME_FILE")
fi
ARCH=x86_64 VERSION="$VERSION" APPIMAGE_EXTRACT_AND_RUN="${APPIMAGE_EXTRACT_AND_RUN:-1}" \
    "$APPIMAGETOOL" "${tool_args[@]}" "$STAGE" "$OUTPUT"
chmod +x "$OUTPUT"

# Verify the AppImage magic and embedded runtime metadata.
file -b "$OUTPUT"
if [[ "$(file -b "$OUTPUT")" != *"ELF 64-bit LSB"* ]]; then
    echo "appimagetool did not produce an ELF AppImage: $OUTPUT" >&2
    exit 1
fi
(cd "$DIST_DIR" && sha256sum "$OUTPUT_NAME" > "$OUTPUT_NAME.sha256")
printf 'AppImage: %s\nSHA256: %s\n' "$OUTPUT" "$(cut -d' ' -f1 "$OUTPUT.sha256")"
