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

The branch baseline for the next audit step is HEAD
`864f548da513ee096543c0df7ce0e94ceff1bbd1` on
`intel-macos-opengl`.

Phase 1 design has been recorded in `docs/64BIT_AUDIT.md`. The GBI migration
has not been implemented; no claims of native compilation or gameplay should be
made from the design document.

Phase 2 now includes a documented host-pointer audit and narrow fixes for PC
texture/TLUT objects, EFB texture keys, executable image ranges, and ARAM/ARQ
host addresses. The Linux build check is blocked by missing SDL2 development
headers and package-install permissions in this environment.

Phase 3 work now enforces `CMAKE_OSX_ARCHITECTURES=x86_64`, a macOS 12
deployment target, predictable configure/build logs, and executable-relative
ROM/settings/keybinding lookup for the macOS target. Native macOS configure,
framework linkage, and runtime behavior remain unverified outside macOS.

Phase 1 GBI implementation has begun. The native `uintptr_t` sidecar and
standalone pointer test are present, but the complete command-consumer
migration has not been certified. `pc/tests/gbi_pointer_test.c` passes under
the Linux LP64 host.

No native macOS compile, launch, or gameplay test has been performed yet.
The target Mac's OpenGL capability has been verified separately, but that does
not establish that the port builds or runs.
