# Intel macOS / OpenGL port status

Target: Intel x86_64 macOS Monterey, using the legacy OpenGL 3.3 PC renderer.
The Radeon HD 6630M on the target Mac mini reports OpenGL 4.1, so the graphics
API version is not the initial blocker.

## Changes currently on this branch

- Added an experimental 64-bit CMake opt-in and Apple OpenGL framework link.
- Added `build_macos.sh` and `BUILDING_MACOS.md`.
- Corrected the PC-side GameCube integer aliases so `s32/u32` remain 32-bit
  and `s64/u64` remain 64-bit on LP64 systems; added compile-time width checks.
- Widened JKRHeap disposer address ranges to `uintptr_t`.
- Replaced several JKRExpHeap pointer-to-`u32` address calculations with
  pointer-width arithmetic.

## Critical remaining blocker: GBI pointer transport

The legacy branch's GBI code assumes a 32-bit host pointer:
`include/PR/gbi.h` contains a static assertion requiring
`sizeof(void*) == sizeof(unsigned int)`. Its runtime pointer-token helper
also encodes most pointers directly into a 32-bit command word, and its
static display-list pointer macros truncate pointers at initialization.

Simply deleting that assertion would be unsafe. The upstream 64-bit runtime
migration solves this differently: it gives PC display-list commands a
native-pointer sidecar and updates the command consumers, matrix ABI, and
associated game code. That change spans many files and cannot safely be
replaced by a one-line cast or by changing the size of `Gfx` in isolation.

The next major implementation task is to backport that pointer-sidecar design
to the legacy OpenGL renderer, including every reader of GBI command payloads
and the custom GX translation layer. Until that is done, the current branch
must be considered source-porting work only, not a buildable or playable port.

## Validation

No native macOS compile, launch, or gameplay test has been performed yet.
The target Mac's OpenGL capability has been verified separately, but that does
not establish that the port builds or runs.
