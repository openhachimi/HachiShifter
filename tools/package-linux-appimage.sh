#!/usr/bin/env bash
# Package an already-built Linux amd64/aarch64 app as a self-contained AppImage.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DIST_DIR="${HACHI_DIST_DIR:-$ROOT/dist}"
VERSION="${HACHI_DISPLAY_VERSION:-dev}"
APPIMAGETOOL="${APPIMAGETOOL:-$(command -v appimagetool 2>/dev/null || true)}"

if [[ "$(uname -s)" != "Linux" ]]; then
    echo "package-linux-appimage.sh requires Linux." >&2
    exit 1
fi
case "$(uname -m)" in
    x86_64|amd64) ARCH_LABEL=amd64; APPIMAGE_ARCH=x86_64 ;;
    aarch64|arm64) ARCH_LABEL=aarch64; APPIMAGE_ARCH=aarch64 ;;
    *) echo "Unsupported Linux architecture: $(uname -m)" >&2; exit 1 ;;
esac
APP_BIN="${1:-$ROOT/build/linux-$ARCH_LABEL/HachiShifterNext_artefacts/Release/HachiShifter Next}"
OUTPUT_NAME="HachiShifter-Next-${VERSION}-Linux-${ARCH_LABEL}.AppImage"
OUTPUT="$DIST_DIR/$OUTPUT_NAME"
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
ELF_INFO="$(file -b "$APP_BIN")"
if [[ "$ELF_INFO" != *"ELF 64-bit LSB"* ]]; then
    echo "Expected a 64-bit ELF executable: $APP_BIN" >&2
    exit 1
fi
if [[ "$ARCH_LABEL" == amd64 && "$ELF_INFO" != *"x86-64"* ]]; then
    echo "Expected an x86-64 ELF executable: $APP_BIN" >&2
    exit 1
fi
if [[ "$ARCH_LABEL" == aarch64 && "$ELF_INFO" != *"aarch64"* ]]; then
    echo "Expected an aarch64 ELF executable: $APP_BIN" >&2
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
cp "$ROOT/juce/resources/icon.png" "$STAGE/hachishifter.png"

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
# Use the bundled loader explicitly. The build machine's ELF interpreter is
# not portable across Linux distributions.
for loader in "$HERE"/lib/ld-linux-*.so.*; do
    if [ -x "$loader" ]; then
        exec "$loader" --library-path "$HERE/lib" "$HERE/HachiShifterNext" "$@"
    fi
done
echo "No bundled dynamic loader found" >&2
exit 127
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
    library=""
    for directory in ${EXTRA_DIRS//:/ }; do
        if [[ -e "$directory/$name" ]]; then
            library="$directory/$name"
            break
        fi
    done
    if [[ -z "$library" ]] && command -v ldconfig >/dev/null 2>&1; then
        library="$(ldconfig -p 2>/dev/null | awk -v name="$name" '$1 == name {print $NF; exit}')"
    fi
    if [[ -n "$library" && -e "$library" ]]; then
        copy_library "$library"
        resolve_dependencies "$STAGE/lib/$name"
    fi
done

# Bundle the dynamic loader and its private NSS helpers so the ELF can be
# started directly by the AppRun loader command above.
LOADER="$(patchelf --print-interpreter "$APP_BIN")"
if [[ -n "$LOADER" && -e "$LOADER" ]]; then
    LOADER_DEST="$STAGE/lib/$(basename "$LOADER")"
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
Platform: Linux ${ARCH_LABEL} (${APPIMAGE_ARCH})
ONNX Runtime: 1.22.0 (CPU, ${APPIMAGE_ARCH})
Standalone AppImage with translation resources and DiffSinger adapter scripts.
Model weights, Python runtimes and voicebanks are not included.
INFO

mkdir -p "$DIST_DIR"
tool_args=(--no-appstream)
if [[ -n "${APPIMAGE_RUNTIME_FILE:-}" ]]; then
    tool_args+=(--runtime-file "$APPIMAGE_RUNTIME_FILE")
fi
ARCH="$APPIMAGE_ARCH" VERSION="$VERSION" APPIMAGE_EXTRACT_AND_RUN="${APPIMAGE_EXTRACT_AND_RUN:-1}" \
    "$APPIMAGETOOL" "${tool_args[@]}" "$STAGE" "$OUTPUT"
chmod +x "$OUTPUT"

# Verify the AppImage magic and embedded runtime metadata.
file -b "$OUTPUT"
if [[ "$(file -b "$OUTPUT")" != *"ELF 64-bit LSB"* ]]; then
    echo "appimagetool did not produce an ELF AppImage: $OUTPUT" >&2
    exit 1
fi
if [[ "$ARCH_LABEL" == amd64 && "$(file -b "$OUTPUT")" != *"x86-64"* ]]; then
    echo "AppImage has the wrong architecture: $OUTPUT" >&2
    exit 1
fi
if [[ "$ARCH_LABEL" == aarch64 && "$(file -b "$OUTPUT")" != *"aarch64"* ]]; then
    echo "AppImage has the wrong architecture: $OUTPUT" >&2
    exit 1
fi
(cd "$DIST_DIR" && sha256sum "$OUTPUT_NAME" > "$OUTPUT_NAME.sha256")
printf 'AppImage: %s\nSHA256: %s\n' "$OUTPUT" "$(cut -d' ' -f1 "$OUTPUT.sha256")"
