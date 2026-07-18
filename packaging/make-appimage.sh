#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build_dir="${BUILD_DIR:-$repo_root/build-appimage}"
appdir="${APPDIR:-$build_dir/AppDir}"

cmake -S "$repo_root" -B "$build_dir" -G Ninja \
  -DCMAKE_BUILD_TYPE="${CMAKE_BUILD_TYPE:-Release}" \
  -DCMAKE_INSTALL_PREFIX=/usr
cmake --build "$build_dir"
cmake --install "$build_dir" --prefix "$appdir/usr"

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

linuxdeploy --appdir "$appdir" --output appimage
