#!/usr/bin/env bash
# ==============================================================================
# package-appimage.sh - FluidCore Standalone Portable AppImage Generator
# ==============================================================================
# Generates a self-contained, portable AppImage package using a pinned
# appimagetool release and an intermediate testable AppDir staging directory.
#
# Usage:
#   ./ops/scripts/package-appimage.sh [--build-dir <dir>] [--output-dir <dir>] [--version <ver>]
# ==============================================================================

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"
cd "${PROJECT_ROOT}"

BUILD_DIR="${PROJECT_ROOT}/build-linux"
OUTPUT_DIR=""
VERSION="$(awk '$1 == "VERSION" { print $2; exit }' CMakeLists.txt)"
APPDIR_ONLY=false

while [[ $# -gt 0 ]]; do
    case "$1" in
        --build-dir)
            BUILD_DIR="$2"
            shift 2
            ;;
        --output-dir)
            OUTPUT_DIR="$2"
            shift 2
            ;;
        --version)
            VERSION="$2"
            shift 2
            ;;
        --appdir-only)
            APPDIR_ONLY=true
            shift
            ;;
        -h|--help)
            echo "Usage: $0 [--build-dir <dir>] [--output-dir <dir>] [--version <ver>] [--appdir-only]"
            exit 0
            ;;
        *)
            echo "Unknown option: $1" >&2
            exit 1
            ;;
    esac
done

if [[ -z "${OUTPUT_DIR}" ]]; then
    OUTPUT_DIR="${BUILD_DIR}/dist"
fi

APP_BIN="${BUILD_DIR}/src/app/fluidcore_app"
if [[ ! -x "${APP_BIN}" ]]; then
    echo "Error: build the GTK application at ${APP_BIN} first." >&2
    exit 1
fi

mkdir -p "${OUTPUT_DIR}"
APPDIR="${OUTPUT_DIR}/AppDir"

echo -e "\033[1;36m[FluidCore AppImage] Assembling intermediate AppDir at ${APPDIR}...\033[0m"
rm -rf "${APPDIR}"
mkdir -p "${APPDIR}/usr/bin"
mkdir -p "${APPDIR}/usr/lib"
mkdir -p "${APPDIR}/usr/share/applications"
mkdir -p "${APPDIR}/usr/share/mime/packages"
mkdir -p "${APPDIR}/usr/share/metainfo"
mkdir -p "${APPDIR}/usr/share/glib-2.0/schemas"

# 1. Copy application binary
cp -p "${APP_BIN}" "${APPDIR}/usr/bin/fluidcore_app"
chmod 755 "${APPDIR}/usr/bin/fluidcore_app"
ln -sf fluidcore_app "${APPDIR}/usr/bin/fluidcore"

install -Dm644 LICENSE "${APPDIR}/usr/share/doc/fluidcore/LICENSE"

# 2. Desktop file and icons
cp -p "${PROJECT_ROOT}/resources/linux/org.fluidcore.platform.desktop" "${APPDIR}/org.fluidcore.platform.desktop"
cp -p "${PROJECT_ROOT}/resources/linux/org.fluidcore.platform.desktop" "${APPDIR}/usr/share/applications/org.fluidcore.platform.desktop"

ICON_SRC="${PROJECT_ROOT}/resources/icons/fluidcore.png"
if [[ -f "${PROJECT_ROOT}/resources/icons/hicolor/256x256/apps/org.fluidcore.platform.png" ]]; then
    ICON_SRC="${PROJECT_ROOT}/resources/icons/hicolor/256x256/apps/org.fluidcore.platform.png"
fi

cp -p "${ICON_SRC}" "${APPDIR}/org.fluidcore.platform.png"
cp -p "${ICON_SRC}" "${APPDIR}/.DirIcon"

if [[ -d "${PROJECT_ROOT}/resources/icons/hicolor" ]]; then
    mkdir -p "${APPDIR}/usr/share/icons"
    cp -rp "${PROJECT_ROOT}/resources/icons/hicolor" "${APPDIR}/usr/share/icons/"
fi

# 3. MIME info & Metainfo
cp -p "${PROJECT_ROOT}/resources/linux/org.fluidcore.platform.xml" "${APPDIR}/usr/share/mime/packages/org.fluidcore.platform.xml"
cp -p "${PROJECT_ROOT}/resources/linux/org.fluidcore.platform.metainfo.xml" "${APPDIR}/usr/share/metainfo/org.fluidcore.platform.metainfo.xml"
cp -p "${PROJECT_ROOT}/resources/linux/org.fluidcore.platform.metainfo.xml" "${APPDIR}/usr/share/metainfo/org.fluidcore.platform.appdata.xml"

# 4. Compile GLib GSettings schemas
if [[ -d "/usr/share/glib-2.0/schemas" ]]; then
    cp -p /usr/share/glib-2.0/schemas/*.xml "${APPDIR}/usr/share/glib-2.0/schemas/" 2>/dev/null || true
    if command -v glib-compile-schemas >/dev/null 2>&1; then
        glib-compile-schemas "${APPDIR}/usr/share/glib-2.0/schemas" || true
    fi
fi

# 5. Resolve and copy non-system runtime shared libraries
echo -e "\033[1;36m[FluidCore AppImage] Bundling required runtime shared libraries...\033[0m"

# Excludelist regex: system base libraries that must be provided by host OS
EXCLUDE_REGEX="^(libc|libm|libpthread|libdl|librt|ld-linux|libresolv|libnss|libutil|libX11|libX11-xcb|libxcb|libGL|libEGL|libGLX|libOpenGL|libdrm|libasound|libstdc\+\+|libgcc_s)\.so"

DEPENDENCIES="$(ldd "${APP_BIN}")"
if grep -q '=> not found' <<< "${DEPENDENCIES}"; then
    echo "Unresolved dependencies in ${APP_BIN}:" >&2
    grep '=> not found' <<< "${DEPENDENCIES}" >&2
    exit 1
fi
LIBS_TO_COPY=()
while IFS= read -r line; do
    # Parse ldd output: "libfoo.so.1 => /path/to/libfoo.so.1 (0x...)"
    if [[ "$line" =~ \=\>[[:space:]]*([^[:space:]]+) ]]; then
        LIB_PATH="${BASH_REMATCH[1]}"
        LIB_NAME="$(basename "${LIB_PATH}")"

        if [[ ! "${LIB_NAME}" =~ ${EXCLUDE_REGEX} ]]; then
            LIBS_TO_COPY+=("${LIB_PATH}")
        fi
    fi
done <<< "${DEPENDENCIES}"

if [[ ${#LIBS_TO_COPY[@]} -gt 0 ]]; then
    cp -p -L "${LIBS_TO_COPY[@]}" "${APPDIR}/usr/lib/"

    # Carry Ubuntu/Debian package notices alongside the bundled libraries.
    if command -v dpkg-query >/dev/null; then
        mapfile -t LIB_FILES < <(realpath "${LIBS_TO_COPY[@]}")
        while IFS= read -r pkg; do
            notice="/usr/share/doc/${pkg}/copyright"
            if [[ -f "$notice" ]]; then
                install -Dm644 "$notice" "${APPDIR}/usr/share/doc/${pkg}/copyright"
            fi
        done < <(dpkg-query -S "${LIB_FILES[@]}" 2>/dev/null | cut -d: -f1 | sort -u)
        cp -a /usr/share/common-licenses "${APPDIR}/usr/share/"
    fi
fi

# 6. Create AppRun launcher trampoline
cat > "${APPDIR}/AppRun" << 'EOF'
#!/bin/sh
set -e

SELF=$(readlink -f "$0")
HERE=${SELF%/*}

export PATH="${HERE}/usr/bin:${HERE}/bin:${PATH}"
export LD_LIBRARY_PATH="${HERE}/usr/lib:${HERE}/lib${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
export XDG_DATA_DIRS="${HERE}/usr/share:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}"

exec "${HERE}/usr/bin/fluidcore_app" "$@"
EOF
chmod 755 "${APPDIR}/AppRun"
# AppImage runs as the person who downloaded it, independent of the build umask.
chmod -R a+rX,go-w "${APPDIR}"

echo -e "\033[1;32m[FluidCore AppImage] Intermediate AppDir staged successfully at ${APPDIR}\033[0m"

if [[ "${APPDIR_ONLY}" == true ]]; then
    echo -e "\033[1;33m[FluidCore AppImage] --appdir-only specified. Skipping AppImage compression.\033[0m"
    exit 0
fi

# 7. Pin both executables. Otherwise appimagetool fetches a moving runtime.
TOOL_DIR="${BUILD_DIR}/tools"
mkdir -p "${TOOL_DIR}"
fetch_verified() {
    local dest="$1" url="$2" sha="$3"
    if [[ ! -f "$dest" ]] || ! printf '%s  %s\n' "$sha" "$dest" | sha256sum --check --status; then
        curl --fail --location --silent --show-error --retry 3 "$url" -o "${dest}.part"
        printf '%s  %s\n' "$sha" "${dest}.part" | sha256sum --check
        mv "${dest}.part" "$dest"
    fi
    chmod +x "$dest"
}

APPIMAGETOOL="${TOOL_DIR}/appimagetool"
RUNTIME="${TOOL_DIR}/runtime-x86_64"
fetch_verified "${APPIMAGETOOL}" \
    https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage \
    ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0
fetch_verified "${RUNTIME}" \
    https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64 \
    2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d

# 8. Compile standalone AppImage
APPIMAGE_NAME="FluidCore-${VERSION}-x86_64.AppImage"
APPIMAGE_PATH="${OUTPUT_DIR}/${APPIMAGE_NAME}"

echo -e "\033[1;36m[FluidCore AppImage] Packaging ${APPIMAGE_NAME} via appimagetool...\033[0m"
export ARCH=x86_64
export NO_APPSTREAM=1
# appimagetool embeds $VERSION into the AppImage's update-information block.
export VERSION

# Always use --appimage-extract-and-run. The tool checks its own dependencies
# (file, mksquashfs, desktop-file-validate) and exits before doing any work, so
# a `--version` capability probe cannot detect FUSE availability: it returns 0
# unconditionally. Extract-and-run sidesteps FUSE entirely, which is required on
# GitHub-hosted runners (no /dev/fuse) and inside containers/WSL.
"${APPIMAGETOOL}" --appimage-extract-and-run --runtime-file "${RUNTIME}" \
    --no-appstream "${APPDIR}" "${APPIMAGE_PATH}"

if [[ ! -f "${APPIMAGE_PATH}" ]]; then
    echo "Error: appimagetool did not produce ${APPIMAGE_PATH}" >&2
    exit 1
fi

chmod 755 "${APPIMAGE_PATH}"
(cd "${OUTPUT_DIR}" && sha256sum "${APPIMAGE_NAME}" > "${APPIMAGE_NAME}.sha256")
echo -e "\033[1;32m[FluidCore AppImage] Successfully generated ${APPIMAGE_PATH} ($(du -h "${APPIMAGE_PATH}" | awk '{print $1}'))\033[0m"
