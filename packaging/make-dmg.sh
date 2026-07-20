#!/usr/bin/env bash
set -euo pipefail

if [[ "$(uname -s)" != "Darwin" ]]; then
  echo "DMG packages must be created on macOS" >&2
  exit 1
fi

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build_dir="${BUILD_DIR:-$repo_root/build-release}"
output_dir="${OUTPUT_DIR:-$build_dir/dist}"

if [[ ! -f "$build_dir/oit-version.txt" ]]; then
  echo "Configure the CMake build directory before creating a DMG: $build_dir" >&2
  exit 1
fi

version="$(tr -d '[:space:]' < "$build_dir/oit-version.txt")"
architecture="$(uname -m)"
temp_root="${TMPDIR:-/tmp}"
workspace="$(mktemp -d "${temp_root%/}/oit-dmg.XXXXXX")"
stage="$workspace/stage"
dmg_root="$workspace/root"
output="$output_dir/oit-$version-macOS-$architecture.dmg"

cleanup() {
  rm -rf "$workspace"
}
trap cleanup EXIT

cmake --install "$build_dir" --prefix "$stage"

source_app="$stage/oit-gui.app"
if [[ ! -d "$source_app" ]]; then
  echo "The configured build does not contain oit-gui.app" >&2
  exit 1
fi

mkdir -p "$dmg_root" "$output_dir"
/usr/bin/ditto "$source_app" "$dmg_root/OIT.app"
ln -s /Applications "$dmg_root/Applications"

rm -f "$output"
/usr/bin/hdiutil create \
  -ov \
  -srcfolder "$dmg_root" \
  -volname "OIT $version" \
  -fs HFS+ \
  -format UDZO \
  "$output"

echo "DMG created at $output"
