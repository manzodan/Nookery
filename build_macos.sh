#!/bin/bash
# Experimental native macOS build for Intel Macs using the legacy OpenGL 3.3 renderer.
# Run from the repository root: ./build_macos.sh

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BUILD_DIR="$SCRIPT_DIR/pc/build-macos"
BIN_DIR="$BUILD_DIR/bin"
LOG_DIR="$BUILD_DIR/logs"
DIAGNOSTICS=0

if [[ "${1:-}" == "--diagnostics" ]]; then
    DIAGNOSTICS=1
fi

if [[ "$(uname -s)" != "Darwin" ]]; then
    echo "Error: this script must run on macOS." >&2
    exit 1
fi

if [[ "$(uname -m)" != "x86_64" ]]; then
    echo "Error: this branch targets Intel x86_64 macOS, not Apple Silicon." >&2
    exit 1
fi

for tool in cmake pkg-config; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "Error: '$tool' is required. Install Xcode Command Line Tools and CMake." >&2
        exit 1
    fi
done

if ! pkg-config --exists sdl2; then
    echo "Error: SDL2 development files were not found by pkg-config." >&2
    echo "Install SDL2 (for example, with MacPorts) and ensure sdl2.pc is on PKG_CONFIG_PATH." >&2
    exit 1
fi

# The decomp's C++ sources rely on GCC's -fpermissive behavior. Apple Clang
# does not implement that flag, so select an installed GCC unless overridden.
if [[ -z "${CC:-}" || -z "${CXX:-}" ]]; then
    for version in 15 14 13 12 11; do
        if command -v "gcc-mp-${version}" >/dev/null 2>&1 && command -v "g++-mp-${version}" >/dev/null 2>&1; then
            CC="gcc-mp-${version}"
            CXX="g++-mp-${version}"
            break
        fi
        if command -v "gcc-${version}" >/dev/null 2>&1 && command -v "g++-${version}" >/dev/null 2>&1; then
            CC="gcc-${version}"
            CXX="g++-${version}"
            break
        fi
    done
fi

if [[ -z "${CC:-}" || -z "${CXX:-}" ]] || ! command -v "$CC" >/dev/null 2>&1 || ! command -v "$CXX" >/dev/null 2>&1; then
    echo "Error: a GCC C/C++ compiler pair is required." >&2
    echo "Set CC and CXX explicitly (for example CC=gcc-mp-14 CXX=g++-mp-14)." >&2
    exit 1
fi

echo "C compiler:   $CC"
echo "C++ compiler: $CXX"
echo "SDL2:         $(pkg-config --modversion sdl2)"
echo
echo "NOTE: 64-bit support is still being ported. This is an experimental compile"
echo "      intended to expose the next source-level issues; it is not a playable build yet."
echo

mkdir -p "$BUILD_DIR"
cd "$BUILD_DIR"
mkdir -p "$LOG_DIR"

if [[ "$DIAGNOSTICS" -eq 1 ]]; then
    echo "macOS:        $(sw_vers -productName) $(sw_vers -productVersion) $(uname -m)"
    echo "SDK:          $(xcrun --show-sdk-path)"
    echo "CMake:        $(cmake --version | head -n 1)"
    echo "pkg-config:   $(pkg-config --version)"
    echo "SDL include:  $(pkg-config --cflags-only-I sdl2)"
    echo "SDL libs:     $(pkg-config --libs sdl2)"
    echo
fi

CC="$CC" CXX="$CXX" cmake .. \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_ARCHITECTURES=x86_64 \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0 \
    -DPC_ALLOW_64BIT=ON \
    -DPC_CONSOLE=ON 2>&1 | tee "$LOG_DIR/cmake-configure.log"

# Keep memory use low for older Intel Macs with limited RAM.
cmake --build . --parallel 1 2>&1 | tee "$LOG_DIR/cmake-build.log"

mkdir -p "$BIN_DIR/rom" "$BIN_DIR/save" "$BIN_DIR/texture_pack"

echo
echo "Build completed. Put your legally obtained GAFE01 Rev 0 image in:"
echo "  $BIN_DIR/rom/"
echo "Then launch:"
echo "  $BIN_DIR/AnimalCrossing"
