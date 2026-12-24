#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
VERSION="${VERSION:-0.5.1}"
VERSION="${VERSION#v}"
VERSION="${VERSION#V}"
DEFAULT_SERVER="${DEFAULT_SERVER:-127.0.0.1:7777}"
MANIFEST_URL="${MANIFEST_URL:-https://github.com/xtkoeller/edgecase/releases/latest/download/manifest.json}"
BUILD_DIR="${BUILD_DIR:-${REPO_ROOT}/build_linux_pkg}"
OUT_DIR="${OUT_DIR:-${REPO_ROOT}/dist}"

# Immutable pinned appimagetool 1.9.1 release with verified SHA-256
APPIMAGETOOL_URL="${APPIMAGETOOL_URL:-https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage}"
APPIMAGETOOL_SHA256="${APPIMAGETOOL_SHA256:-ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0}"

echo "[build_appimage] Configuring Edgecase v${VERSION} (Linux x64 Player Client)..."
cmake -S "${REPO_ROOT}" -B "${BUILD_DIR}" \
  -DCMAKE_BUILD_TYPE=Release \
  -DEDGECASE_BUILD_APP=ON \
  -DEDGECASE_BUILD_STUDIO=OFF \
  -DEDGECASE_STATIC_LINUX_STDLIB=ON \
  -DEDGECASE_APP_VERSION="${VERSION}" \
  -DEDGECASE_DEFAULT_SERVER="${DEFAULT_SERVER}" \
  -DEDGECASE_UPDATE_MANIFEST_URL="${MANIFEST_URL}"

echo "[build_appimage] Building Release edgecase_app..."
cmake --build "${BUILD_DIR}" --target edgecase_app -j"$(nproc)"
strip "${BUILD_DIR}/edgecase_app"

mkdir -p "${OUT_DIR}"
APPDIR="${BUILD_DIR}/AppDir"
rm -rf "${APPDIR}"
mkdir -p "${APPDIR}/usr/bin" \
         "${APPDIR}/usr/share/applications" \
         "${APPDIR}/usr/share/icons/hicolor/scalable/apps"

cp "${BUILD_DIR}/edgecase_app" "${APPDIR}/usr/bin/edgecase_app"
chmod 0755 "${APPDIR}/usr/bin/edgecase_app"

cat > "${APPDIR}/AppRun" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
HERE="$(dirname "$(readlink -f "${0}")")"
exec "${HERE}/usr/bin/edgecase_app" "$@"
EOF
chmod 0755 "${APPDIR}/AppRun"

cp "${REPO_ROOT}/packaging/linux/edgecase.desktop" "${APPDIR}/edgecase.desktop"
cp "${REPO_ROOT}/packaging/linux/edgecase.desktop" "${APPDIR}/usr/share/applications/edgecase.desktop"
cp "${REPO_ROOT}/packaging/linux/edgecase.svg" "${APPDIR}/edgecase.svg"
cp "${REPO_ROOT}/packaging/linux/edgecase.svg" "${APPDIR}/.DirIcon"
cp "${REPO_ROOT}/packaging/linux/edgecase.svg" "${APPDIR}/usr/share/icons/hicolor/scalable/apps/edgecase.svg"

TOOL_PATH="${BUILD_DIR}/appimagetool-x86_64.AppImage"
if [[ ! -f "${TOOL_PATH}" ]]; then
  echo "[build_appimage] Downloading pinned appimagetool 1.9.1..."
  curl -fsSL --proto '=https' -o "${TOOL_PATH}" "${APPIMAGETOOL_URL}"
fi
echo "${APPIMAGETOOL_SHA256}  ${TOOL_PATH}" | sha256sum -c -
chmod 0755 "${TOOL_PATH}"

OUT_APPIMAGE="${OUT_DIR}/Edgecase-${VERSION}-linux-x64.AppImage"
rm -f "${OUT_APPIMAGE}"
ARCH=x86_64 "${TOOL_PATH}" --appimage-extract-and-run --no-appstream "${APPDIR}" "${OUT_APPIMAGE}"
chmod 0755 "${OUT_APPIMAGE}"

echo "[build_appimage] Verifying AppImage --version..."
VER_OUT="$("${OUT_APPIMAGE}" --appimage-extract-and-run --version)"
echo "[build_appimage] Output: ${VER_OUT}"
if [[ "${VER_OUT}" != *"${VERSION}"* ]]; then
  echo "error: AppImage --version output did not contain ${VERSION}" >&2
  exit 1
fi

sha256sum "${OUT_APPIMAGE}"
echo "[build_appimage] Packaged: ${OUT_APPIMAGE}"
