#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build-appimage"
APPDIR="${ROOT_DIR}/Honeycomb.AppDir"

echo "==> Building Honeycomb (Release)..."
cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" -DCMAKE_BUILD_TYPE=Release
cmake --build "${BUILD_DIR}" -j"$(nproc)"

echo "==> Assembling AppDir..."
rm -rf "${APPDIR}"
mkdir -p "${APPDIR}/usr/bin" "${APPDIR}/usr/share/applications" "${APPDIR}/usr/share/icons/hicolor/scalable/apps"

install -Dm755 "${BUILD_DIR}/honeycomb" "${APPDIR}/usr/bin/honeycomb"
install -Dm644 "${ROOT_DIR}/resources/honeycomb.desktop" "${APPDIR}/usr/share/applications/honeycomb.desktop"
install -Dm644 "${ROOT_DIR}/resources/honeycomb.desktop" "${APPDIR}/honeycomb.desktop"
install -Dm644 "${ROOT_DIR}/resources/honeycomb.svg" "${APPDIR}/usr/share/icons/hicolor/scalable/apps/honeycomb.svg"
install -Dm644 "${ROOT_DIR}/resources/honeycomb.svg" "${APPDIR}/honeycomb.svg"

cat > "${APPDIR}/AppRun" << 'EOF'
#!/usr/bin/env bash
HERE="$(dirname "$(readlink -f "${0}")")"
exec "${HERE}/usr/bin/honeycomb" "$@"
EOF
chmod +x "${APPDIR}/AppRun"

if command -v linuxdeploy >/dev/null 2>&1; then
    linuxdeploy --appdir "${APPDIR}" --output appimage
elif command -v appimagetool >/dev/null 2>&1; then
    ARCH="$(uname -m)" appimagetool "${APPDIR}" "${ROOT_DIR}/Honeycomb-x86_64.AppImage"
else
    echo "AppDir assembled at: ${APPDIR}"
    echo "Install 'linuxdeploy' or 'appimagetool' to bundle it into a standalone .AppImage."
fi
