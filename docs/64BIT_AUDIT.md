# Phase 1 GBI 64-bit audit

Status: native-sidecar implementation started; full consumer migration remains.

## Baseline

- Branch: `intel-macos-opengl`
- HEAD: `864f548da513ee096543c0df7ce0e94ceff1bbd1`
- Base source: legacy OpenGL/Nookery source line from `legacy-v0.9.3` ancestry
- Target: Intel `x86_64`
- Reference migration: upstream commit `fbf5bd43a071c3e49e917a8779fdea8082030d5c`

This document separates console data formats from host pointer data. It does not
authorize changing fixed-width game structures or merging the upstream commit.

## Critical current representation

`Gfx` is currently a union whose generic command layout is:

```c
typedef struct {
    unsigned int w0;
    unsigned int w1;
} Gwords;

typedef union {
    Gwords words;
    /* ... command overlays ... */
    long long int force_structure_alignment;
} Gfx;
```

On the PC target, `include/PR/gbi.h` asserts that `sizeof(void*) ==
sizeof(unsigned int)`. It is therefore unsafe on LP64 hosts.

The legacy macros currently encode pointers in several ways:

- `_GBI_STATIC_PTR(s)` casts a native pointer to `unsigned int`.
- `_GBI_RUNTIME_PTR(s)` asks `pc_gbi_pack_runtime_ptr()` to encode a pointer.
- The runtime helper tags aligned pointers in a low bit and stores odd pointers
  in a global rotating token table.
- `pc_gbi_unpack_runtime_ptr()` treats 32-bit command words as handles/pointers.

These mechanisms do not preserve a general 64-bit address, do not prove pointer
lifetime, and cannot distinguish stale or stale-table entries reliably.

## Pointer-bearing command map

### Generic GBI DMA and move commands

The following macros in `include/PR/gbi.h` carry a pointer through `Gfx`:

- `gDma0p` / `gsDma0p`: DMA address
- `gDma1p` / `gsDma1p`: address plus length/parameter
- `gDma2p` / `gsDma2p`: address plus length/index/offset
- `gSPVertex`: vertex data
- `gSPDisplayList` / `gSPBranchList`: nested display-list addresses
- `gSPMatrix`: matrix address
- `gSPViewport`, `gSPLookAt`, `gSPLight`, and related move-memory macros
- `gSPForceMatrix` and split matrix-move macros
- `gSPLoadUcodeEx`: ucode text/data addresses
- `gSPDma_io`: DMA data address
- `gSPBranchLessZraw`: display-list address
- `gSetImage` / `gDPSetTextureImage`: texture or image address

The legacy code uses the generic pointer overlay for DMA address fields and
`w1` for several texture, ucode, matrix, branch, and move-memory payloads.

### Dolphin/libforest extensions

`include/libforest/gbi_extensions.h` adds pointer-bearing paths for:

- `gDPLoadTLUT_Dolphin`
- `gsDPLoadTLUT_Dolphin`
- `gsDPSetTextureImage_Dolphin`
- `gDPSetTextureImage_Dolphin`
- Dolphin and custom display-list/TLUT state

These macros currently contain the same `_GBI_STATIC_PTR` and
`_GBI_RUNTIME_PTR` casts.

### Matrix ABI

`include/PR/gbi.h` declares `Mtx_t` as `long Mtx_t[4][4]`. On LP64 hosts,
`long` is 64-bit, so this must not be used as the 32-bit console matrix
layout. It also has host-hostile structures containing host pointers, notably
`uSprite_t`; they require command-specific host-only handling rather than
global replacement of fixed-width types.

## Consumer inventory

Primary GBI consumers:

- `src/static/libforest/emu64/emu64.c`
- `src/static/libforest/emu64/emu64_utility.c`
- `src/static/libforest/emu64/emu64_print.cpp`
- `include/libforest/gbi_extensions.h`
- `pc/src/pc_gx.c` and related files under `pc/src`

Specific consumer classes include:

| Command/data | Legacy fields/uses | Risk |
|---|---|---|
| Display list/DMA | `dma.addr`, `w1`, `gfx_p` arithmetic | Pointer or segment address can be truncated |
| Vertex | `dma.addr`, `G_VTX` | Real host pointer must reach Vtx consumers |
| Matrix | `dma.addr`, `G_MTX`, matrix display | Host pointer and 32-bit fixed matrix cells both required |
| Move memory | `movemem.data` | Viewport, lights, look-at, and matrix payloads |
| Nested display list | `G_DL`, `G_BRANCH_Z` | Pointer lifetime and nested stack behavior |
| Texture/image | `setimg.dram`, `imgaddr`, Dolphin TLUT fields | Width/pitch/address fields must stay separate |
| Ucode | `G_RDPHALF_1`, `G_LOAD_UCODE` | Two-command pointer transport |
| Text/menus | PC text drawing writes `Gfx.words.w1` | Must preserve console payload semantics |

## Proposed representation

### Decision

For the legacy PC target, preserve the low 32-bit `w0/w1` command overlay but
add a host-native address field to `Gwords`:

```c
typedef struct {
    unsigned int w0;
    unsigned int w1;
#ifdef TARGET_PC
    uintptr_t address;
#endif
} Gwords;
```

This yields a 16-byte PC `Gfx` command in place of the console 8-byte layout.
The layout change is intentional and host-only. It requires atomically updating
all producers and consumers.

### Why this is preferred

- It cannot truncate a native pointer.
- It preserves the low `w1` payload for command overlays and console word
  decoding.
- Static initializers can set a real native pointer as a host sidecar.
- Copy, move, nested-list, and reallocation behavior is ordinary struct
  value/copy behavior.
- It avoids a global handle table and rotating stale handles.
- It matches the narrow upstream 64-bit GBI representation pattern.

Preserving an 8-byte `Gfx` is not selected. A separate external sidecar would
require command identity, static-list lifetime, nested-list ownership, and copy
tracking; that is a larger and more collision-prone design for this legacy
source line.

### Pointer APIs

On `TARGET_PC`:

- `_GBI_SET_POINTER(command, pointer)` writes `w1` to a console-compatible
  32-bit overlay and writes the native value to `address`.
- `_GBI_GET_POINTER(command)` returns `address` when populated, otherwise
  falls back to a console/segment `w1` value.

No `_GBI_*` API may cast a host pointer directly to `u32`.

On non-PC targets, pointer behavior remains the original fixed-width console
representation and fixed-width `Gfx` size.

## Upstream reference comparison

Commit `fbf5bd43a071c3e49e917a8779fdea8082030d5c`:

- Adds the native `uintptr_t address` sidecar to `Gwords`.
- Adds `_GBI_SET_POINTER` and `_GBI_GET_POINTER`.
- Changes pointer-bearing GBI macros and static initializers.
- Uses `s32` for `Mtx_t` on PC.
- Changes pointer arithmetic and segment resolution to host-width types.
- Updates many EMU64 consumers to resolve native pointers before dereference.
- Also contains unrelated 64-bit game/runtime fixes spanning 164 files.

The adapted scope should exclude unrelated actor, audio, card, heap, and modern
renderer changes. The minimum first slice is GBI layout, matrix width, GBI
macros/extensions, segment resolution, EMU64 consumers, and PC GX pointer uses.

## Migration order

1. Update `Gwords`/`Gfx` and add compile-time layout assertions.
2. Add PC `_GBI_SET_POINTER`/`_GBI_GET_POINTER` helpers.
3. Convert pointer-bearing macros in `include/PR/gbi.h`.
4. Convert pointer-bearing macros in `include/libforest/gbi_extensions.h`.
5. Remove pointer token packing from `pc/src/pc_gbi_runtime.c`.
6. Update segment and pointer resolution in
   `src/static/libforest/emu64/emu64_utility.c` and `emu64.hpp`.
7. Update all pointer-bearing branches in
   `src/static/libforest/emu64/emu64.c` and `emu64_print.cpp`.
8. Audit `pc/src/pc_gx.c` and neighboring GX display-list code for `Gfx` copies
   and pointer payload assumptions.
9. Update matrix and host-only structures separately with fixed-width assertions.
10. Add unit tests and run AddressSanitizer where available.

## Required unit-test cases

- Ordinary heap pointer
- Naturally aligned pointer
- Unaligned pointer if the API permits it
- Null pointer
- Pointer above the 4 GB boundary
- Static display list
- Dynamic display list
- Nested display list
- Two simultaneous command buffers
- Command-buffer copy
- Command-buffer move/reallocation
- Reused command-buffer memory
- Invalid or zero sidecar without a valid command
- Pointer lifetime before and after display-list cleanup
- AddressSanitizer test run

Tests must allocate and encode real 64-bit addresses. A test that only uses
low-address allocations is insufficient.

## Remaining risks

- Every `sizeof(Gfx)` user and display-list allocation must be migrated.
- Static initializers need a PC-only native pointer field.
- Matrix and host-only structure sizes are separate from GBI command size.
- Console segment values must remain distinguishable from native pointers.
- Upstream consumer changes must be adapted to this branch's legacy EMU64/OpenGL
  source, not copied wholesale.

## Phase 2 host-pointer fixes

The following host-pointer sites are now separated from console `u32` values:

- Texture objects use a host-side pointer table keyed by object address.
  `GXTexObj` and `GXTlutObj` ABI fields no longer receive truncated native
  addresses.
- Texture and TLUT cache keys use `uintptr_t` rather than `u32` pointer values.
- EFB capture keys use `uintptr_t`.
- Executable image range globals use `uintptr_t`.
- ARAM/ARQ MRAM addresses use `ARQAddress` on `TARGET_PC`; this is
  `uintptr_t` for the PC build and remains `u32` for console builds.
- JKR ARAM command source/destination fields use `ARQAddress`.
- Audio/DVD/JKR DMA call sites no longer cast MRAM host pointers to `u32`.

Remaining Phase 2 risks:

- `pc/src/pc_aram.c` still uses a `u32` ARAM offset, which is appropriate for
  the 16 MB ARAM address space.
- Main-memory DMA parameters must be distinguished from 32-bit ARAM offsets at
  every call site.
- Heap block fields with `int mAllocatedSpace` should be checked for overflow
  and signed/unsigned arithmetic when arena sizes exceed 2 GB.
- `pc/src/pc_gx.c` display-list pointer sidecars should be unified with the
  eventual GBI `Gfx.address` representation rather than maintained separately.

Automated validation is currently blocked in this Codespace by missing SDL2
development headers and no permission to install system packages.

## Phase 1 implementation evidence

The following implementation changes are now present:

- `Gwords` has a PC-only `uintptr_t address` sidecar at offset 8.
- PC `Gfx` is asserted to be 16 bytes.
- `_GBI_SET_POINTER`/`_GBI_GET_POINTER` replace runtime 32-bit token packing
  in the core GBI and Dolphin/libforest pointer-bearing macros.
- `Mtx_t` remains fixed-width 32-bit cells on PC.
- `emu64::seg2k0()` no longer uses the removed runtime packer.
- `pc/src/pc_gbi_runtime.c` was removed from the build.

A standalone LP64 test in `pc/tests/gbi_pointer_test.c` passes. It verifies
ordinary and aligned allocations, null, an address above 4 GB, command copy,
static command data, nested command buffers, and stale/zero sidecar fallback.
