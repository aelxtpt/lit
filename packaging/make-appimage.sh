#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build_dir="${BUILD_DIR:-$repo_root/build-appimage}"
appdir="${APPDIR:-$build_dir/AppDir}"
output_dir="${OUTPUT_DIR:-$build_dir}"

cmake -S "$repo_root" -B "$build_dir" -G Ninja \
  -DCMAKE_BUILD_TYPE="${CMAKE_BUILD_TYPE:-Release}" \
  -DCMAKE_INSTALL_PREFIX=/usr \
  -DOIT_FETCH_SDL3="${OIT_FETCH_SDL3:-OFF}"
cmake --build "$build_dir"
cmake --install "$build_dir" --prefix "$appdir/usr"

if [[ ! -x "$appdir/usr/bin/oit-gui" ]]; then
  echo "oit-gui was not built; SDL3 and Vulkan development dependencies are required" >&2
  exit 1
fi

desktop_file="$appdir/usr/share/applications/io.github.aelxtpt.oit.desktop"
icon_file="$appdir/usr/share/icons/hicolor/512x512/apps/io.github.aelxtpt.oit.png"
cp "$desktop_file" "$appdir/io.github.aelxtpt.oit.desktop"
cp "$icon_file" "$appdir/io.github.aelxtpt.oit.png"

cat > "$appdir/AppRun" <<'APPRUN'
#!/usr/bin/env bash
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
exec "$here/usr/bin/oit-gui" "$@"
APPRUN
chmod +x "$appdir/AppRun"

if ! command -v linuxdeploy >/dev/null 2>&1; then
  echo "AppDir created at $appdir"
  echo "Install linuxdeploy to produce the final AppImage:"
  echo "  linuxdeploy --appdir '$appdir' --output appimage"
  exit 0
fi

version="$(tr -d '[:space:]' < "$build_dir/oit-version.txt")"
architecture="$(uname -m)"
mkdir -p "$output_dir"

export OUTPUT="${APPIMAGE_OUTPUT:-$output_dir/OIT-$version-linux-$architecture.AppImage}"
linuxdeploy --appdir "$appdir" --output appimage

if [[ ! -f "$OUTPUT" ]]; then
  echo "linuxdeploy did not create the expected AppImage: $OUTPUT" >&2
  exit 1
fi

echo "AppImage created at $OUTPUT"
