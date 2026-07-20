#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 2 ]]; then
  echo "usage: $0 <build-directory> <release-tag>" >&2
  exit 2
fi

build_dir="$1"
release_tag="$2"
version_file="$build_dir/oit-version.txt"

if [[ ! -f "$version_file" ]]; then
  echo "CMake version file was not generated: $version_file" >&2
  exit 1
fi

project_version="$(tr -d '[:space:]' < "$version_file")"
expected_tag="v$project_version"

if [[ "$release_tag" != "$expected_tag" ]]; then
  echo "release tag $release_tag does not match CMake project version $project_version" >&2
  echo "expected tag: $expected_tag" >&2
  exit 1
fi

echo "Release tag $release_tag matches OIT $project_version"
