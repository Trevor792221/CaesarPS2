#!/bin/bash
# Prints the version that follows the newest version tag: next-version.sh [patch|minor|major]
set -e
latest=$(git tag --list 'v*' | grep -E '^v[0-9]+\.[0-9]+\.[0-9]+$' | sort -V | tail -1 || true)
if [ -z "$latest" ]; then
    echo v1.0.0
    exit
fi
IFS=. read -r major minor patch <<< "${latest#v}"
case "${1:-patch}" in
    major) echo "v$((major + 1)).0.0" ;;
    minor) echo "v$major.$((minor + 1)).0" ;;
    patch) echo "v$major.$minor.$((patch + 1))" ;;
    *) echo "Unknown version part: $1" >&2; exit 1 ;;
esac
