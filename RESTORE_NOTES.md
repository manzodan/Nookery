# Nookery legacy OpenGL renderer restore — branch notes

Branch: `legacy-gl-restore` (from master `1295ed19`). Local branch only —
do not push to origin.

Goal: restore the legacy OpenGL renderer from `origin/legacy-v0.9.3` into the
1.0 (Aurora) codebase, selectable at build time with
`NOOKERY_RENDERER={aurora,legacy-gl}` (default `aurora`). The two backends
are never linked together.

## Stage 1 — branch + skeleton (done)

- Branch `legacy-gl-restore` created from master `1295ed19`.
- Legacy files restored from `origin/legacy-v0.9.3` into `pc/legacy-gl/`,
  renamed with a `legacy_gl_` prefix so they cannot collide with Aurora
  symbols:
  - `legacy_gl_gx.c` (was `pc/src/pc_gx.c`, 2413 lines)
  - `legacy_gl_gx_tev.c` (was `pc/src/pc_gx_tev.c`, 600 lines)
  - `legacy_gl_gx_texture.c` (was `pc/src/pc_gx_texture.c`, 921 lines)
  - `legacy_gl_gbi_runtime.c` (was `pc/src/pc_gbi_runtime.c`) — restored
    for reference but **not compiled** (see below)
  - `legacy_gl_gx_internal.h` (was `pc/include/pc_gx_internal.h`)
  - `legacy_gl_shader_seed.h` (was `pc/include/pc_shader_seed.h`)
  - `legacy_gl_profiler.h` / `legacy_gl_profiler.c` (was `pc_profiler.*`)
  - `legacy_gl_texture_pack.h` — NEW stub (see Stage 2)
  - `shaders/default.vert`, `shaders/default.frag`
  - `glad/` — vendored loader (`include/glad/gl.h`, `include/KHR/khrplatform.h`,
    `src/gl.c`)
  - `legacy_gl.h` / `legacy_gl.cpp` — NEW glue (GL context + Aurora stubs)
- NOT brought back: `pc_vi.c`, `pc_main.c` (Aurora owns windowing/main).
- `NOOKERY_RENDERER` CMake option added (root `CMakeLists.txt`):
  - `legacy-gl` sets `AURORA_ENABLE_GX OFF` (CACHE BOOL FORCE) before
    `add_subdirectory(extern/aurora)`, excludes `aurora::gx` from linking,
    adds the legacy sources + glad, adds `pc/legacy-gl` and
    `pc/legacy-gl/glad/include` to the include path, defines
    `NOOKERY_RENDERER_LEGACY_GL=1`, and copies `pc/legacy-gl/shaders` next
    to the executable (TEV shaders are loaded CWD-relative,
    `shaders/default.vert`).
  - The `aurora::gx` link is conditional via a generator expression, so the
    target is never referenced when it does not exist.
- Guarded hooks in `pc/src/aurora_main.cpp` (both backends untouched apart
  from these):
  - `pc_legacy_gl_init()` after `aurora_initialize()` (creates the GL 3.3
    core context on Aurora's SDL3 window, loads glad, runs `pc_gx_init()`).
  - `pc_legacy_gl_begin_frame()` in `ac_aurora_begin_frame()` (runs
    `pc_gx_begin_frame()`).
  - `pc_legacy_gl_end_frame()` in `ac_aurora_end_frame()` in place of
    `aurora_end_frame()` (SDL_GL_SwapWindow).
- `pc/src/aurora_platform.cpp`, `aurora_vi.cpp`, audio, saves, DVD untouched.

## Stage 2 — ABI adaptation (done)

- **GXTexObj 64-byte layout (decision made):** Aurora's public `GXTexObj`
  is 64 bytes (`u32 dummy[16]` in `extern/aurora/include/dolphin/gx/GXStruct.h`);
  the legacy 22-word u32 array (88 bytes) would overflow it and its
  IMAGE_PTR slot truncated host pointers to u32. The restored texture code
  uses a packed 64-byte struct (`LegacyGLTexObj` in
  `legacy_gl_gx_texture.c`, `_Static_assert(sizeof == 64)`):
  `uintptr_t image_ptr` + width/height/format/wrap_s/wrap_t/mipmap/
  min_filter/mag_filter + ci_format/tlut_name + gl_tex + f32
  min_lod/max_lod/lod_bias. `GXInitTexObjLOD`'s bias_clamp/edge_lod/
  max_aniso were written but never read, so they are accepted and dropped.
  `GXTlutObj` is a 16-byte struct with a `uintptr_t`-wide data pointer
  (fits Aurora's 40-byte `GXTlutObj`). All `o[TEXOBJ_*]`/`o[TLUTOBJ_*]`
  access sites were rewritten to struct fields; the texture cache
  (`TexCacheEntry.data_ptr/tlut_ptr`) and the EFB-capture keys are
  `uintptr_t`.
- **GXSetArray:** 5-arg form with `bool le` per Aurora's `GXGeometry.h`
  (parameter ignored; emu64 hands the renderer LE data).
- **GXInit:** returns `GXFifoObj*` per Aurora's `GXManage.h` (a static
  opaque object; the only caller, `JUTGraphFifo`, stores the pointer
  without dereferencing it). Uses Aurora's `GXFifoObj` from
  `<dolphin/gx/GXFifo.h>`; the local typedef was removed.
- **GXCallDisplayList:** `const void* list` per the Aurora header.
- **GXGetFifoBase/GXGetFifoSize:** `const GXFifoObj*` per `GXFifo.h`.
- **Removed duplicate definitions** (already defined in
  `pc/src/aurora_platform.cpp`): `GXAbortFrame`, `GXSetCurrentGXThread`,
  `GXReadXfRasMetric`. `GXGetCurrentGXThread` also removed: it has no
  in-tree definition anywhere and its only caller (`src/static/libultra/
  shutdown.c`) is not in the CMake build.
- **Display lists:** no adaptation needed. The only game-side recording is
  `copy_efb_to_texture` in `src/game/m_play.c:665-671` (records exactly
  `GXSetTexCopySrc`, `GXSetTexCopyDst`, `GXSetCopyFilter`, `GXCopyTex`
  between `GXBeginDisplayList`/`GXEndDisplayList`, replayed via
  `gGXCallDisplayList` → emu64 `dl_G_DL`). The legacy `GXSetTexCopy*`/
  `GXCopyTex` already record into the private 4-op stream (`g_pc_gx_dl`)
  when active, so the legacy 4-op format works unchanged with the 1.0 game.
- **Texture filtering setting:** legacy `pc_gx_texture.c` used
  `g_pc_settings.texture_filtering`, which does not exist in 1.0's
  `PCSettings`. The restored code honours the GX min-filter request as-is.
- **Texture packs:** legacy `pc_texture_pack.h` / `pc_texture_pack_*` were
  replaced in 1.0 by `acgc_texture_replacements.cpp` (Aurora-based, no
  GL-side lookup). The hook is stubbed inactive
  (`legacy_gl_texture_pack.h`: `pc_texture_pack_active()` returns 0, so
  the renderer decodes the game's own textures).
- **Profiler:** restored `pc_profiler.h/.c` work against SDL3 as-is
  (`SDL_GetPerformanceCounter/Frequency` exist in SDL3); the header now
  includes `<SDL3/SDL.h>` explicitly.
- **`pc_gbi_runtime.c` not compiled:** the legacy renderer never calls
  `pc_gbi_pack/unpack_runtime_ptr`; the uintptr_t Gwords sidecar in 1.0
  supersedes it. The file is restored for reference only.
- **GL context / present:** created on Aurora's SDL3 window
  (`aurora_get_window()`) inside `pc_legacy_gl_init()` in
  `pc/legacy-gl/legacy_gl.cpp`; `pc_gx_begin_frame()` runs from
  `ac_aurora_begin_frame()`; present is `SDL_GL_SwapWindow` from
  `ac_aurora_end_frame()`. `pc_gx_init()` itself is pure GL state setup
  (assumes a current context).
- **Aurora GX stubs** (`pc/legacy-gl/legacy_gl.cpp`, needed because
  `aurora_gx` is not linked but `pc/src` still calls these symbols):
  `AuroraSetViewportPolicy` (no-op), `AuroraGetRenderSize` (window size via
  `aurora_get_window_size()`), `AuroraGXSync` (GXFlush),
  `aurora_get_stats()` (static zeroed `AuroraStats`), `aurora_get_fps()`
  (0.0f), `aurora_enable_vsync()` (`SDL_GL_SetSwapInterval`).
- **UI rendering in the legacy build is untested/open:** with
  `AURORA_ENABLE_GX OFF`, Aurora runs `BACKEND_NULL` plus an SDL_Renderer
  for ImGui; `ac_aurora_end_frame()` still calls `acgc::ui::update()` /
  `ac_debug_imgui_draw()` before the GL swap. Whether ImGui draws correctly
  over the GL framebuffer has not been verified (no gameplay test possible;
  see blocked items).

## Stage 3 — 64-bit port (done, adapted from PR #48)

Adapted, NOT a verbatim cherry-pick. Master had already done much of PR #48
differently (named types `JKRAramAddress`/`JKRAramCallbackArg` = `uintptr_t`,
the Gwords sidecar, Aurora's own `arq.h` with `uintptr_t` ARQ params), so
each item below was scoped against the headers the CMake build actually uses.

Done:
- **Type headers:** `libs/dolphin/include/dolphin/types.h` — PR's TARGET_PC
  fixed-width `s32`/`u32`/`s64`/`u64` (`int32_t`/`uint32_t`/…) + INT_MIN/MAX
  guards (TARGET_PC-only, so GC decomp matching is unaffected).
  `include/types.h` — added `s32_compat`/`u32_compat` (`int32_t`/`uint32_t`)
  under TARGET_PC. `libs/dolphin/include/dolphin/os/OSUtil.h` —
  TARGET_PC `OSRoundUp/Down32B` using `uintptr_t`. The effective
  `<dolphin/types.h>` for the CMake build (`extern/aurora/include`) was
  already fixed-width; `include/PR/ultratypes.h` already delegates to it
  under TARGET_PC, so neither needed changes.
- **`src/game/m_card.c` hunks verbatim** (3): `bg_info->data =
  (void*)((uintptr_t)data + ofs)` ×2, `IS_ALIGNED((uintptr_t)buf, 32)`.
  (File is excluded from the CMake build — `pc/src/pc_m_card.c` is the PC
  replacement — but the hunks are ported as specified.)
- **`pc_image_base`/`pc_image_end` → `uintptr_t`** (`pc/include/pc_platform.h`,
  `pc/src/aurora_main.cpp`). They are declared/defined but have no other
  uses in the tree.
- **JKRAram widening** (`include/JSystem/JKernel/JKRAram.h` +
  `JKRAram.cpp`, `JKRAramBlock.cpp`, `JKRAramHeap.cpp`, `JKRAramStream.cpp`,
  `JKRAramArchive.cpp`): `JKRAramBlock` ctor/`mAddress`/`getAddress()`,
  `JKRAramHeap` ctor/`mHeadAddress`/`mTailAddress`, `JKRAram::mAudio/Graph/
  UserMemoryPtr` + `getAudioMemory()`, `mainRamToAram`/`aramToMainRam`
  address params, `JKRAramStreamCommand::mAddress`,
  `write_StreamToAram_Async` address overload, `JKRAramToMainRam`/
  `JKRMainRamToAram` inlines — all to `JKRAramAddress` (= `uintptr_t`).
  `JKRDecompressFromAramToMainRam`'s `src` and the static `srcAddress`
  → `uintptr_t`; `decodeSZS` now reads the YAZ0 size with
  `JKRDECOMP_READU32BE` (host is little-endian; the old `*(u32*)` read the
  big-endian header bytes swapped). No logic changes were ported (PR's
  `checkOkAddress` `&&`→`||` and `newGroupID` reorder were NOT applied).
- **JKRDecomp / JKRDvdAramRipper** (`JKRDecomp.h`, `JKRDvdAramRipper.h` +
  `JKRDvdAramRipper.cpp`): `JKRDecompressFromDVDToAram`/
  `FromAramToMainRam` address params, `loadToAram`/`loadToAram_Async`/
  `JKRDvdToAram` address params, `decompSZS_subroutine`/`dmaBufferFlush`
  → `uintptr_t`. (`DecompCallback` and `JKRADCommand::LoadCallback` were
  already `JKRAramCallbackArg` on master.)
- **jaudio headers** (`cmdstack.h`, `dspproc.h`, `heapctrl.h` + `.c`):
  `JPorthead_._00/_04` → `uintptr_t`, `Add_PortcmdOnce`/`Add_Portcmd` take
  `uintptr_t*`, `Get_Portcmd` returns `uintptr_t`, and the command-dispatch
  offset `p + 0x14` becomes `p + 5 * sizeof(uintptr_t)` (5 pointer-sized
  words on 64-bit); `DsetupTable`/`DsyncFrame`/`DiplSec`/`DagbSec` →
  `uintptr_t` args (TARGET_PC no-op block of `dspproc.c` only; the GC block
  stays `u32`) with `(uintptr_t)` casts at the `dspbuf.c`/`dspinterface.c`
  call sites; `Jac_InitMotherHeap`'s `startAddr` param → `uintptr_t`.

Deliberately NOT ported (with reasons):
- **`JKRArchive::mFileEntryDataPtrs` mechanism:** master already parses
  RARC entries field-by-field (`read_big_endian_u32` into a heap array in
  `JKRArchivePri.cpp`), never casting raw file bytes to `SDIFileEntry*`,
  so the 0x14-vs-0x18 stride problem PR fixed does not exist on master.
- **`dolphin/ar.h` / `ai.h`:** the repo-root `include/dolphin/` copies do
  not exist on master. The effective copies are Aurora's: `ai.h` already
  has `AIInitDMA(uintptr_t...)` under TARGET_PC; `ar.h` still uses `u32`
  for `ARStartDMA`/`ARAlloc`, but those are ARAM offsets (16 MB range),
  not host pointers, and `ar.h` is an Aurora submodule (not edited).
  Aurora's `arq.h` already declares `ARQPostRequest` with `uintptr_t`
  source/dest (though its `ARQRequest` struct fields stay `u32`).
- **`JKRAramArchive::getAramAddress*` / `fetchResource_subroutine` /
  jsyswrapper bridge:** stay `u32` — the game-side boundary
  `JW_GetAramAddress` returns `u32` and ARAM offsets fit in `u32`.
- **JKRHeap operator new malloc-fallback / `pc_is_arena_ptr`:** master has
  a different redesign (`size_t` + `JKRHeapToken`); not ported.
- **jsyswrap `SystemHeapSize`, heap enlargements, `data/model`
  `sizeof(Gfx)` offsets, `bankread`/`waveread` `PTconvert`,
  `dspbuf`/`dspinterface` beyond the call-site casts above,
  `audiothread.c` message switch, `channel.c` `OS_BASE_CACHED` removals,
  `track.c`, `emusound.c`, `ar.c`/`arq.c`, `initial_menu.c` `OSMessage`:
  remaining §1.3/§1.4 audio/DVD items, not ported in this stage; they are
  open items (see below).
- **Left OUT (open items):** the `_PC` audio relocation subsystem and the
  pointer-recovery fallback — record as open, do not reintroduce.
- **Known limitation:** `jaheap_::startAddress` stays `u32`
  (`heapctrl.h`); only `Jac_InitMotherHeap`'s parameter was widened, as
  in PR #48.
- **Include order:** still to be confirmed from `compile_commands.json`
  during Stage 4.


## Stage 4 — verify (BLOCKED — see below)

Build commands used:
- `cmake --preset relwithdebinfo -DNOOKERY_RENDERER=legacy-gl`
- `cmake --preset relwithdebinfo -DNOOKERY_RENDERER=aurora` (regression check)
- `cmake --build --preset relwithdebinfo` (not reached for legacy-gl)

Build deps installed via apt on this VM (2026-12-01): `ninja-build`,
`libxcursor-dev libxi-dev libxinerama-dev libxrandr-dev libxss-dev
libxxf86vm-dev libxrender-dev libxkbcommon-x11-dev libxtst-dev libegl-dev
libgl-dev libdbus-1-dev libusb-1.0-0-dev libpulse-dev libpipewire-0.3-dev
libsndio-dev libjack-jackd2-dev` (SDL3 Linux dependencies).

What WAS verified:
- **Default (aurora) backend configures and generates cleanly** with all
  Stage 1–3 changes (`cmake --preset relwithdebinfo
  -DNOOKERY_RENDERER=aurora` → "Configuring done", "Generating done",
  5270 TUs). A `NOOKERY_RENDERER` cache-stickiness bug found during this
  check was fixed: `AURORA_ENABLE_GX` is now set explicitly in BOTH
  branches (it previously stayed OFF in the cache when switching back to
  `aurora`).
- **Stage 3 TUs compile:** 14 touched translation units built
  successfully in the default build dir with ninja
  (`JKRAram*.cpp`, `JKRDecomp.cpp`, `JKRDvdAramRipper.cpp`,
  `JKRCompArchive.cpp`, `cmdstack.c`, `dspproc.c`, `dspbuf.c`,
  `dspinterface.c`, `heapctrl.c`, `pc/src/aurora_main.cpp`).
- **Legacy renderer TUs compile:** all 6 restored files pass
  `gcc -fsyntax-only` with the build's include flags
  (`legacy_gl_gx.c`, `legacy_gl_gx_tev.c`, `legacy_gl_gx_texture.c`,
  `legacy_gl_profiler.c`, `glad/src/gl.c`, `legacy_gl.cpp`). Two real
  errors found and fixed this way: `g_pc_model_viewer_no_cull` (was
  defined in legacy `pc_model_viewer.c`, not restored — now defined as 0
  in `legacy_gl_gx.c`) and `Uint32`/`SDL_GetTicks` in the TEV file
  (now includes `<SDL3/SDL.h>`); `GXFlush` declaration added to
  `legacy_gl.h` for the glue file.
- **Include order confirmed** from `build/relwithdebinfo/
  compile_commands.json`: `-I include -I pc/include … -I
  extern/aurora/include`; `libs/dolphin/include` appears on NO command
  line, so the effective `<dolphin/types.h>` is Aurora's fixed-width copy.

What is BLOCKED — first failing error (legacy-gl configure):
```
CMake Error at extern/borealis/CMakeLists.txt:531 (find_package):
  Could not find a package configuration file provided by "RmlUi" ...
```
Root cause (architectural, not a missing package): Aurora fetches RmlUi
inside `if (AURORA_ENABLE_GX)` (`extern/aurora/extern/CMakeLists.txt:113
…:288 …:306`), so `AURORA_ENABLE_GX OFF` skips the fetch and borealis's
`find_package(RmlUi CONFIG REQUIRED)` fails. That is only the first
symptom — with GX OFF, `aurora_core`'s RmlUi sources (`lib/rmlui.cpp`,
`WebGPURenderInterface.cpp`, …) cannot compile at all: they include
`../webgpu/gpu.hpp` and `../gfx/*.hpp`, which need Dawn
(`<webgpu/webgpu_cpp.h>`) and the `gfx::*` symbols that live in the
`aurora_gx` target, and they link the `rmlui` / `rmlui_backends` targets
that are only created inside the GX block. Aurora's ImGui backend
(`lib/imgui.cpp`) is likewise GX-gated (`aurora_core.cmake:63-68`).
In short, Aurora's whole UI stack (RmlUi + ImGui) is WebGPU/Dawn-based
and inseparable from `AURORA_ENABLE_GX ON`, while the legacy renderer
requires GX OFF (linking `aurora::gx` would duplicate every `GX*`
symbol the legacy renderer defines). The Stage 2 plan's
`AURORA_ENABLE_GX OFF` assumption did not account for this coupling.
- **Blocked — macOS build:** no macOS host here.
- **Blocked — gameplay test:** no GAFE01 disc image here.

Candidate paths forward (decision needed — not attempted here):
1. **GL RmlUi backend for the legacy build:** keep `AURORA_ENABLE_GX
   OFF`, set `AURORA_ENABLE_RMLUI OFF` so Aurora skips its WebGPU RmlUi
   sources, fetch RmlUi in the root CMakeLists, and implement the small
   `aurora::rmlui` API (`get_context`, `is_initialized`,
   `process_input`, `set/get_ui_scale`, `set_input_type/layer`,
   `set_glass_light_dir`, texture providers) on top of RmlUi's stock
   GL3 renderer + SDL platform backend (`Backends/RmlUi_Renderer_GL3`,
   `RmlUi_Platform_SDL`), rendering the context each frame before the
   GL swap. ImGui would still need a path (Aurora creates an
   SDL_Renderer for it with BACKEND_NULL; whether
   `lib/imgui.cpp` can be enabled without GX is untested). Runtime
   correctness cannot be verified on this VM (no disc image).
2. **UI-less legacy build:** set `AURORA_ENABLE_RMLUI OFF` and
   `BOREALIS_ENABLE_UI OFF` for legacy-gl and provide stub
   `acgc::ui::*` implementations (prelaunch menu gone; the game would
   need a `--disc` path to start). Functional regression; not attempted.
3. **Revisit GX-ON-with-stubs:** keep GX ON (Aurora fetches/builds
   everything) but don't link `aurora::gx`, stubbing the
   `gx::fifo::*`/`gfx::*` symbols `aurora_core` needs. Untested; the
   WebGPU surface and the GL context would then share one SDL window.


## Open items

- GXTexObj 64-byte decision — MADE (keep Aurora's layout, adapt legacy code).
- `_PC` audio relocation subsystem — left out, open.
- Pointer-recovery fallback (`pc_gbi_ptr.h` truncation/recovery) — left out,
  open. GBI pointer handling uses the existing uintptr_t Gwords sidecar.
- Remaining §1.3/§1.4 audio/DVD widening not ported in Stage 3 (see Stage 3
  notes): `jsyswrap` SystemHeapSize, heap enlargements, `data/model`
  `sizeof(Gfx)` offsets, `bankread`/`waveread` `PTconvert`,
  `audiothread.c` message switch, `channel.c` `OS_BASE_CACHED` removals,
  `track.c`, `emusound.c`, `ar.c`/`arq.c`, `initial_menu.c` `OSMessage`,
  JKRHeap operator new malloc-fallback.
- `jaheap_::startAddress` still `u32` (only `Jac_InitMotherHeap`'s
  parameter was widened).
- macOS build — blocked (no macOS host).
- Gameplay test — blocked (no GAFE01 disc image).
- UI rendering (RmlUi/ImGui) in the legacy-gl build — untested, see Stage 2.
- Include order confirmation from `compile_commands.json` — pending Stage 4.
