#!/bin/bash
# Builds the tools for Windows and Linux: builder/build.sh [version] [output directory]
set -e
VERSION="${1:-dev}"
OUTPUT="$(realpath -m "${2:-"$(dirname "$0")/../build"}")"
cd "$(dirname "$0")"
mkdir -p "$OUTPUT"

build_tool() {
    CGO_ENABLED=0 GOOS=$1 GOARCH=amd64 go build -trimpath -ldflags "-s -w -X main.version=$VERSION" -o "$OUTPUT/$2" .
    echo "Created $OUTPUT/$2"
}
build_tool windows caesar3-ps2-builder-windows.exe
build_tool linux caesar3-ps2-builder-linux
# An archive, because a direct download would lose the permission to execute it
tar -C "$OUTPUT" -czf "$OUTPUT/caesar3-ps2-builder-linux.tar.gz" caesar3-ps2-builder-linux
