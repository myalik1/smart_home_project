#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

BUILD_DIR="${BUILD_DIR:-${REPO_ROOT}/build-gui-release}"
OUTPUT_DIR="${OUTPUT_DIR:-${REPO_ROOT}/dist}"
TOOLS_DIR="${TOOLS_DIR:-${BUILD_DIR}/tools}"
SKIP_BUILD="${SKIP_BUILD:-0}"

if [[ "${BUILD_DIR}" != /* ]]; then
    BUILD_DIR="${REPO_ROOT}/${BUILD_DIR}"
fi
if [[ "${OUTPUT_DIR}" != /* ]]; then
    OUTPUT_DIR="${REPO_ROOT}/${OUTPUT_DIR}"
fi
if [[ "${TOOLS_DIR}" != /* ]]; then
    TOOLS_DIR="${REPO_ROOT}/${TOOLS_DIR}"
fi

if [[ "${SKIP_BUILD}" != "1" ]]; then
    cmake -S "${REPO_ROOT}" -B "${BUILD_DIR}" -G Ninja \
        -DBUILD_BACKEND=OFF \
        -DBUILD_GUI=ON \
        -DBUILD_GUI_TESTS=OFF \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX=/usr
    cmake --build "${BUILD_DIR}" --parallel
fi

APPDIR="${BUILD_DIR}/AppDir"
rm -rf "${APPDIR}"
DESTDIR="${APPDIR}" cmake --install "${BUILD_DIR}"

BIN_PATH="${APPDIR}/usr/bin/SmartHomeGui"
DESKTOP_PATH="${APPDIR}/usr/share/applications/smarthome-gui.desktop"
ICON_PATH="${APPDIR}/usr/share/icons/hicolor/256x256/apps/smarthome-gui.png"

for required in "${BIN_PATH}" "${DESKTOP_PATH}" "${ICON_PATH}"; do
    if [[ ! -f "${required}" ]]; then
        echo "ERROR: Missing expected installed file: ${required}" >&2
        exit 1
    fi
done

mkdir -p "${TOOLS_DIR}" "${OUTPUT_DIR}"

LINUXDEPLOY="${TOOLS_DIR}/linuxdeploy-x86_64.AppImage"
LINUXDEPLOY_QT="${TOOLS_DIR}/linuxdeploy-plugin-qt-x86_64.AppImage"

if [[ ! -x "${LINUXDEPLOY}" ]]; then
    curl -fsSL -o "${LINUXDEPLOY}" \
        "https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage"
    chmod +x "${LINUXDEPLOY}"
fi

if [[ ! -x "${LINUXDEPLOY_QT}" ]]; then
    curl -fsSL -o "${LINUXDEPLOY_QT}" \
        "https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-x86_64.AppImage"
    chmod +x "${LINUXDEPLOY_QT}"
fi

QMAKE_BIN="$(command -v qmake6 || command -v qmake || true)"
if [[ -z "${QMAKE_BIN}" ]]; then
    echo "ERROR: qmake6 or qmake not found on PATH." >&2
    exit 1
fi

QT_LIB_DIR="$("${QMAKE_BIN}" -query QT_INSTALL_LIBS)"
export LD_LIBRARY_PATH="${QT_LIB_DIR}${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
export APPIMAGE_EXTRACT_AND_RUN=1
export NO_STRIP="${NO_STRIP:-true}"
export QMAKE="${QMAKE_BIN}"
export EXTRA_QT_PLUGINS="tls;imageformats"
export OUTPUT="${OUTPUT_DIR}/SmartHomeGui.AppImage"
export PATH="${TOOLS_DIR}:${PATH}"

"${LINUXDEPLOY}" \
    --appdir "${APPDIR}" \
    --desktop-file "${DESKTOP_PATH}" \
    --icon-file "${ICON_PATH}" \
    --plugin qt \
    --output appimage

if [[ ! -x "${OUTPUT}" ]]; then
    echo "ERROR: AppImage was not created or is not executable: ${OUTPUT}" >&2
    exit 1
fi

echo "Created Linux AppImage: ${OUTPUT}"
