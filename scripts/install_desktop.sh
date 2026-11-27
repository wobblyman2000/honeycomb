#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build"

echo "==> Building Honeycomb (Release)..."
cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" -DCMAKE_BUILD_TYPE=Release
cmake --build "${BUILD_DIR}" -j"$(nproc)"

echo "==> Installing to ~/.local..."
install -Dm755 "${BUILD_DIR}/honeycomb" "${HOME}/.local/bin/honeycomb"
install -Dm644 "${ROOT_DIR}/resources/honeycomb.svg" "${HOME}/.local/share/icons/hicolor/scalable/apps/honeycomb.svg"
install -Dm644 "${ROOT_DIR}/resources/honeycomb.desktop" "${HOME}/.local/share/applications/honeycomb.desktop"

if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "${HOME}/.local/share/applications" || true
fi

echo "==> Done! Honeycomb is now installed in your application launcher."
