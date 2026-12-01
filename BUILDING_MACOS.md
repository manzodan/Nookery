# Experimental Intel macOS build

This branch targets Intel Macs running macOS Monterey or later with the legacy
OpenGL 3.3 renderer. The Radeon HD 6630M driver on the target Mac mini reports
OpenGL 4.1, which is sufficient for that renderer.

## Requirements

- Intel x86_64 Mac and Xcode Command Line Tools
- CMake
- SDL2 development headers and library, discoverable with `pkg-config`
- GCC and G++ (the current decomp build uses GCC-specific `-fpermissive`;
  Apple Clang is not a drop-in replacement)
- A legally obtained USA Animal Crossing GameCube disc image, GAFE01 Rev 0

On MacPorts, install the compiler, CMake, SDL2 and pkg-config ports. The exact
GCC version suffix depends on the installed MacPorts compiler; set `CC` and
`CXX` if automatic detection does not find it.

## Build

From the repository root:

```sh
bash build_macos.sh
```

For compiler, SDK, architecture, CMake, SDL2, and OpenGL diagnostics:

```sh
bash build_macos.sh --diagnostics
```

Configure and build output is saved under:

```
pc/build-macos/logs/cmake-configure.log
pc/build-macos/logs/cmake-build.log
```

The build is deliberately serialized (`--parallel 1`) to reduce memory use on
older machines. CMake output and compiler errors are useful diagnostics during
the ongoing 64-bit port.

Place the disc image in:

```
pc/build-macos/bin/rom/
```

The expected executable path is:

```
pc/build-macos/bin/AnimalCrossing
```

## Current status

This is an experimental source-porting branch, not a release or a known-working
build. The 64-bit migration is incomplete: GameCube ABI-sized integers must stay
32-bit, while native host pointers must use pointer-width types. Display-list
pointer transport and remaining pointer arithmetic still require auditing.
A successful compile is not yet evidence that the game boots or runs correctly.
