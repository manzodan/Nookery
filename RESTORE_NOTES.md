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


## Stage 4 — verify (BLOCKED — see below; blocker resolved in Stage 5)

> **Update (Stage 5):** the RmlUi configure blocker below is RESOLVED —
> the legacy-gl configure now succeeds (see Stage 5). The Stage 4
> "BLOCKED" label is kept for the record; the remaining Stage 4 work
> (legacy-gl link + aurora regression check) moved to Stage 5.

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


## Stage 5 — GL RmlUi + ImGui backends for the legacy build (done — path 1 chosen 2026-12-01)

Danny chose candidate path 1 from Stage 4 ("I would go with your
recommendations" — the recommendation was path 1, a real GL RmlUi backend,
since he asked for a complete app).

### API surface mapped (verified from source)
- Public `aurora::rmlui` API (`extern/aurora/include/aurora/rmlui.hpp`,
  guarded by `#ifdef AURORA_ENABLE_RMLUI`): `get_context()`,
  `is_initialized()`, `set_input_type()`, `set_input_layer()`,
  `set_ui_scale()`, `get_ui_scale()`, `set_glass_light_dir(float x, float y)`,
  `process_input(const input::InputEvent&)`,
  `register_texture_provider()` / `unregister_texture_provider()`, plus
  `TouchStartEvent`/`TouchMoveEvent`/`TouchEndEvent`/`TouchCancelEvent`
  constants and the `RuntimeTexture` struct / `TextureProvider` type.
  Internal `lib/rmlui.hpp` (WebGPU-specific) adds `initialize(...)`,
  `handle_window_event(...)`, `record_frame(...)`, `shutdown()`.
- Game/Borealis callers of the public API: `pc/src/ui/ui.cpp`
  (`get_context`, `is_initialized`), `pc/src/ui/touch_controls.cpp` and
  `touch_controls_editor.cpp` (Touch*Event constants),
  `extern/borealis/src/ui/ui.cpp` (`is_initialized`, `get_context`,
  `set_ui_scale`), `extern/borealis/src/ui/input.cpp` (`process_input`,
  `set_input_layer`, `get_context`),
  `extern/borealis/src/ui/string_button.cpp` (`set_input_type`),
  `extern/borealis/src/ui/document.cpp` (`get_context`).
- ImGui: nothing in `pc/` or borealis calls `aurora::imgui::*`;
  `aurora_imgui_add_texture` has **no callers** in `pc/src`. Only
  `pc/src/aurora_debug.cpp` uses `ImGui::` directly (F3 debug overlay,
  `ac_debug_imgui_init` is the `imGuiInitCallback`, declared in
  `pc/include/aurora_debug.h`). So the legacy build does NOT need the
  `aurora::imgui` namespace — only the Dear ImGui library itself, stock
  SDL3/OpenGL3 backends, and a call to `ac_debug_imgui_init`.
- `borealis_ui` also uses Dear ImGui directly:
  `extern/borealis/src/ui/menu_bar.cpp:10` includes `<imgui.h>`.
- Aurora's `aurora_begin_frame()` / `aurora_end_frame()` are **no-ops
  returning true** without GX, so the prelaunch loop in `run_prelaunch()`
  never presented in the legacy build either — it calls
  `aurora_end_frame()` directly, not `ac_aurora_end_frame()`.
- `acgc::ui::update()` (`pc/src/ui/ui.cpp:128`) only updates documents
  via `borealis::ui::update()` — it does NOT call `context->Update()` or
  render; so RmlUi context update/render and ImGui render must happen
  in/around `pc_legacy_gl_end_frame()` before the swap.

### Backend design (new files in `pc/legacy-gl/`, legacy-gl build only)
- `legacy_gl_rmlui.hpp` / `legacy_gl_rmlui.cpp` — implements the public
  `aurora::rmlui` API on RmlUi's stock `RenderInterface_GL3` +
  `SystemInterface_SDL`. `RenderInterface_GL` subclasses
  `RenderInterface_GL3` and overrides `LoadTexture` (runtime texture
  providers first, else PNG via `SDL_LoadPNG_IO` + premultiply-alpha, the
  same approach as Aurora's WebGPU `LoadTexture`; no SDL_image needed —
  only PNG is used by the UI, the prelaunch logo).
  `SystemInterface_GL` subclasses `SystemInterface_SDL`, overrides
  `LogMessage` (stderr), `ActivateKeyboard`/`DeactivateKeyboard` (via
  `aurora::input::TextInputSession`), adds `SetInputType`/`SetInputLayer`.
  Input handling is adapted from Aurora's `lib/rmlui.cpp` (16 tracked
  touches, mouse capture, key modifiers, scroll, cancel paths) with a GL
  coordinate mapping: content covers the whole framebuffer, window coords
  scale linearly (`content = window * fb/width`). `set_glass_light_dir`
  stores the direction only (stock GL3 has no "glass" filter shader; no
  current document uses it — the filter is still registered for parity).
  `legacy_gl_rmlui_render_frame()`: sync metrics → `SetViewport` →
  `context->Update()` → `BeginFrame()` → `Render()` → `EndFrame()`, no
  `Clear()` (would wipe the scene; GL3 `BeginFrame` backs up GL state
  and `EndFrame` restores it).
- `legacy_gl_imgui.hpp` / `legacy_gl_imgui.cpp` — Dear ImGui context +
  stock SDL3/OpenGL3 backends (`ImGui_ImplOpenGL3_Init("#version 330")`),
  calls `ac_debug_imgui_init(&size)` after context creation, forwards SDL
  events to ImGui via an `SDL_AddEventWatch` (returns true so events stay
  queued for the game). Known limitation, recorded in the header: no
  capture arbitration between the debug overlay and the game input router
  — while the overlay is open the game also receives keyboard/mouse
  input; overlay is hidden by default. `aurora_imgui_add_texture` is NOT
  provided (no callers).
- `rmlui_gl_loader.h` — custom GL loader header for RmlUi (see glad note
  below).
- RmlUi GL3 `BeginFrame` backs up GL state; `RmlGL3::Initialize()` must
  run BEFORE creating a `RenderInterface_GL3` (the constructor compiles
  shaders) and the render interface must be deleted BEFORE
  `RmlGL3::Shutdown()`. `Rml::Log::Message` is printf-style.
- Aurora helper classes reused as sources (no WebGPU/Dawn deps):
  `FileInterface_SDL.cpp`, `RuntimeTextureProvider.cpp`
  (dependency-free; implements `register_texture_provider` /
  `unregister_texture_provider` / `load_runtime_texture`),
  `GlassFilter.cpp`, `ImageEffects.cpp`. `SystemInterface_Aurora.cpp` is
  NOT reused (includes `../webgpu/gpu.hpp`); the GL version subclasses
  `SystemInterface_SDL` directly.
- Stock `RmlUi_Backend_SDL_GL3::Initialize` creates its OWN SDL window
  and GL context and swaps the window itself — it does NOT fit the legacy
  build, which must use Aurora's existing SDL3 window and the GL context
  created by `pc_legacy_gl_init()`. The underlying pieces are reused
  individually (`RenderInterface_GL3`, `SystemInterface_SDL`).
- Stock GL3 `LoadTexture` supports only 24/32-bit uncompressed TGA; the
  stock SDL_GL3 backend subclasses it to load via SDL_image. The GL
  backend here loads PNG via SDL3 instead (see above).
- Stock GL3 `CompileFilter` supports opacity/blur/drop-shadow/brightness/
  contrast/invert/grayscale/sepia — NOT "glass". No usage of "glass" or
  `backdrop-filter` was found in `pc/src`, `pc/res`, or borealis
  (only a `--editor-backdrop` CSS variable).
- **glad collision (found at link time):** RmlUi's bundled glad 2 loader
  and the legacy vendored glad1 define the same global symbols
  (`glad_gl*`, `gladLoadGL`). The earlier "two loaders coexist"
  assumption was wrong. Fixed with
  `RMLUI_GL3_CUSTOM_LOADER="rmlui_gl_loader.h"` (RmlUi then includes
  legacy glad1's `<glad/gl.h>` instead of its bundled glad2;
  `RmlGL3::Initialize()`/`Shutdown()` become no-ops and the legacy glad1
  functions loaded by `pc_legacy_gl_init()` are used). The two glad
  headers must never be included in the same translation unit.
- `FetchContent_MakeAvailable(imgui)` works as populate-only: upstream
  imgui has no CMakeLists.txt and CMake skips `add_subdirectory`.
- RmlUi CMake options are all OFF by default for samples/tests. RmlUi
  defines `rmlui` INTERFACE lib linking `rmlui_core` + `rmlui_debugger`;
  alias `RmlUi::Core` exists after FetchContent, so borealis's
  `if (NOT TARGET RmlUi::Core) find_package(RmlUi CONFIG REQUIRED)` is
  skipped.
- `imgui_impl_opengl3.cpp` default loader links libGL directly (no glad
  symbols); `ImGui_ImplSDL3_InitForOpenGL(window, gl_context)` takes
  `void*`. SDL3's `SDL_EventFilter` returns `bool`, not `int`.

### CMake (root `CMakeLists.txt`, legacy-gl branch only)
- `AURORA_ENABLE_RMLUI` now set explicitly in BOTH branches (OFF for
  legacy-gl, ON for aurora) — same cache-stickiness pattern as
  `AURORA_ENABLE_GX`.
- Between `add_subdirectory(extern/aurora)` and
  `add_subdirectory(extern/borealis)`: FetchContent RmlUi (same pinned
  commit/hash as Aurora) + `rmlui_backends_gl` static lib from
  `RmlUi_Platform_SDL.cpp` + `RmlUi_Renderer_GL3.cpp` (PUBLIC define
  `RMLUI_SDL_VERSION_MAJOR=3`, PUBLIC include `${rmlui_SOURCE_DIR}/Backends`,
  PRIVATE define `RMLUI_GL3_CUSTOM_LOADER="rmlui_gl_loader.h"`, PRIVATE
  includes `pc/legacy-gl` and `pc/legacy-gl/glad/include`, links
  `RmlUi::Core` + `${AURORA_SDL3_TARGET}`); FetchContent Dear ImGui (same
  pinned v1.91.9b-docking/hash) + `imgui` static lib (imgui.cpp,
  imgui_demo.cpp, imgui_draw.cpp, imgui_tables.cpp, imgui_widgets.cpp,
  misc/cpp/imgui_stdlib.cpp; PUBLIC includes `${imgui_SOURCE_DIR}` +
  `extern/aurora/include`, PUBLIC define
  `IMGUI_USER_CONFIG="aurora/imgui_config.h"`, sources
  `extern/aurora/lib/imgui_config.cpp`, links SDL3) + `imgui_backends_gl`
  static lib (`imgui_impl_sdl3.cpp` + `imgui_impl_opengl3.cpp`, PUBLIC
  links imgui + SDL3).
- sqlite3 provision (same pattern as Aurora, whose sqlite block is
  GX-gated): system SQLite3 first (`find_package(SQLite3)` /
  `SQLite::SQLite3` / pkg-config), else FetchContent the sqlite
  amalgamation zip (same URL/hash as Aurora) and build a `sqlite3` static
  lib. The aurora build had fetched the amalgamation
  (`build/relwithdebinfo/_deps/sqlite3-src` exists); no
  `/usr/include/sqlite3.h` on this VM.
- After `add_subdirectory(extern/borealis)`:
  `target_compile_definitions(borealis_ui PRIVATE AURORA_ENABLE_RMLUI)`
  and `target_link_libraries(borealis_ui PRIVATE imgui)`.
- `acgc` legacy-gl block: added sources `legacy_gl_rmlui.cpp`,
  `legacy_gl_imgui.cpp`, and Aurora's `FileInterface_SDL.cpp`,
  `RuntimeTextureProvider.cpp`, `GlassFilter.cpp`, `ImageEffects.cpp`;
  PRIVATE include `extern/aurora/lib`; compile definitions
  `NOOKERY_RENDERER_LEGACY_GL=1` + `AURORA_ENABLE_RMLUI`; links
  `rmlui_backends_gl`, `imgui`, `imgui_backends_gl` (RmlUi::Core comes
  transitively via `borealis::ui` PUBLIC).
- `acgc_texture_replacements.cpp` is excluded from `PC_SOURCES` in the
  legacy-gl build (it drives Aurora's GX-gated `aurora::texture::*`,
  which does not exist with GX OFF). Its public API is stubbed in
  `pc/legacy-gl/legacy_gl.cpp` (`directory()` → empty path,
  `registration_count()` → 0, `reload()`/`shutdown()` no-ops) — the
  legacy pack system is already stubbed inactive
  (`pc_texture_pack_active() == 0`), so there are never any
  replacements. Callers: `aurora_main.cpp` (reload/shutdown) and the
  settings UI (count/path row, will show 0/empty).
- Pinned versions reused: RmlUi commit
  `f00a0fee38391b2f927114e11bea18dc0a7dba1e` (SHA256
  `6d9fd1164b7873c9dfba72d724753bda9e3db8280c9af802eed8e2a12035f152`);
  Dear ImGui v1.91.9b-docking (SHA256
  `466fdef9b18de15f0bb6e288e3d00ffa3d82200ec458ce5e4f724a161d9528a5`);
  sqlite amalgamation 3510300 (SHA256
  `acb1e6f5d832484bf6d32b681e858c38add8b2acdfd42ac5df24b8afb46552b4`).

### Hooks in `pc/legacy-gl/legacy_gl.cpp` and `pc/src/aurora_main.cpp`
- `pc_legacy_gl_init()` calls `legacy_gl_rmlui_initialize()` then
  `legacy_gl_imgui_initialize(window, s_gl_context)` after
  `pc_gx_init()` (both failure paths shut down what was started and
  destroy the GL context); `pc_legacy_gl_shutdown()` calls
  `legacy_gl_imgui_shutdown()` + `legacy_gl_rmlui_shutdown()` before
  `pc_gx_shutdown()` (both shutdowns are idempotent/no-op when not
  initialized); `pc_legacy_gl_begin_frame()` adds
  `legacy_gl_imgui_new_frame()` after `pc_gx_begin_frame()`;
  `pc_legacy_gl_end_frame()` renders RmlUi then ImGui, then
  `SDL_GL_SwapWindow`.
- `run_prelaunch()` legacy branch calls `pc_legacy_gl_begin_frame()`
  after `aurora_begin_frame()` and `pc_legacy_gl_end_frame()` instead of
  `aurora_end_frame()` (first prelaunch frame clears black —
  `GXSetCopyClear` below sets the theme colour for the next frame).
  All four shutdown sites (no-launch return 0, dvd-open failure, assets
  failure, final return) call `pc_legacy_gl_shutdown()` after
  `acgc::ui::shutdown()` and before `aurora_shutdown()`, guarded by
  `#ifdef NOOKERY_RENDERER_LEGACY_GL`.

### Six missing GX symbols (found at link, implemented in `pc/legacy-gl/legacy_gl_gx.c`)
After the UI backends, the link failed on 6 undefined references, all
pre-existing gaps in the restored legacy renderer (1.0 additions /
unrestored files), not UI-backend issues. All six are now implemented:
- **GX render mode objects** (`GXNtsc480IntDf`, `GXNtsc480Int`, + 21
  siblings): defined as zeroed `u8[64]` arrays, exactly as
  `origin/legacy-v0.9.3` `pc/src/pc_misc.c` did (the legacy renderer
  ignores the render mode). The strict Aurora header
  (`dolphin/gx/GXFrameBuffer.h`) cannot be included — this file defines
  several GX functions with loose signatures (`void*` instead of typed
  pointers) that conflict with it, the same reason it can't include
  `GXTev.h`. The game only takes these objects' addresses
  (`emu64_init2(&GXNtsc480IntDf)`, JFWSystem, JUTException, jsyswrap),
  and 64 bytes covers `sizeof(GXRenderModeObj)` (= 60) with padding.
  All 23 objects declared in Aurora's header are defined, not just the
  two referenced, to prevent future link errors.
- **`GXBeginIndexed(vtxfmt, nVerts, indices, nIndices)`** (declared in
  `extern/aurora/include/dolphin/gx/GXGeometry.h:28`; called once, from
  `emu64::pc_draw_preprocessed_geometry`, `emu64.c:3006`): indexed
  triangles over the submitted unique vertices. Aurora writes
  `GX_AURORA_DRAW_INDEXED` with `GX_TRIANGLES` and asserts non-empty
  inputs with `nIndices % 3 == 0`. Implementation mirrors `GXBegin`
  (same state setup, `current_primitive = GX_TRIANGLES`,
  `expected_vertex_count = nVerts` so the auto-flush behaviour is
  preserved) plus `indexed` / `indexed_index_count` / `indexed_indices`
  fields on `PCGXState` (`legacy_gl_gx_internal.h`). The index list is
  copied (malloc) — the caller's geometry-cache entry could be evicted
  between Begin and the deferred flush. Indexed batches are
  non-deferrable (`deferrable = !g_gx.indexed && ...` in
  `pc_gx_flush_vertices`) so they never merge into the pending direct
  run; the immediate-draw tail uploads the indices to the EBO and calls
  `glDrawElements(GL_TRIANGLES, index_count, GL_UNSIGNED_SHORT, 0)`,
  then re-uploads the static quad index buffer to the EBO so later
  QUADS draws are correct, and frees the copied indices. Indices are
  0-based within the batch, so they still match after
  `pc_gx_draw_pending()` shifts the batch's verts down to the buffer
  start. Degenerate input (NULL/empty) falls back to an empty direct
  begin; allocation failure falls back to a direct batch. `GXBegin`
  clears stale indexed state (a 0-vert indexed batch that never flushed)
  so a following direct batch cannot inherit it. Display-list path
  needs no special-casing (GXBeginIndexed executes immediately like
  GXBegin; the 4-op DL stream is only for copy ops).
- **`GXCreateFrameBuffer(w, h)` / `GXRestoreFrameBuffer()` /
  `GXDestroyCopyTex(dest)`** (called only from
  `pc/src/aurora_mouse_cursor.cpp`, invoked from emu64 NOOPs during
  normal gameplay when the mouse moves): Aurora's contract
  (`GXAurora.cpp:94-104`, `GXExtra.cpp:24-29`) is begin/end offscreen
  rendering plus freeing the GPU copy-texture keyed by a CPU pointer.
  Implementation: a cached FBO (RGBA8 color texture + 24-bit depth
  renderbuffer), created/recreated on size change, bound in
  `GXCreateFrameBuffer`, cleared to transparent `(0,0,0,0)` with depth
  clear — the same as Aurora's offscreen pass (`clear = true`,
  `clearValue (0,0,0,0)`, `clearDepth = true`). A no-op Create would
  NOT have been acceptable: the cursor would render onto the main
  framebuffer and corrupt the game view, and the copy would capture the
  wrong content. While the FBO is bound, logical GX coordinates map 1:1
  onto it (Aurora's `logical_fb_size()` returns the render target size
  when offscreen, so `map_logical_viewport`/`map_logical_scissor` use
  scale 1): a `pc_gx_target_size()` helper returns the current target's
  GL pixel size + the logical FB size GX coords map from (main: window
  <- 640x480; offscreen: FBO size <- FBO size), and `GXSetViewport`,
  `GXSetScissor`, and `pc_gx_copy_tex_execute_impl` scale/clamp against
  it (aspect remap is skipped while offscreen). The game's capture DL
  sets its own scissor (`texture_size`) and viewport (`VIEW_SIZE`), so
  no viewport is forced here. `GXRestoreFrameBuffer` binds framebuffer
  0, restores the window viewport, and invalidates the cached GL
  viewport/scissor state (the game's next `GXSetViewport`/`GXSetScissor`
  calls re-apply for the main framebuffer). `GXDestroyCopyTex` drops
  the EFB capture entry for the dest pointer via a new
  `pc_gx_efb_capture_destroy()` (deletes its GL texture; a plain no-op
  would leak one GL texture per cursor resize). `pc_gx_copy_tex_execute_impl`
  already reads the currently-bound framebuffer with `glReadPixels` and
  stores a full-res GL texture keyed by dest pointer (EFB capture),
  which is how the cursor texture is substituted at `GXLoadTexObj` time.
  FBO + copied indices are freed in `pc_gx_shutdown()`.
- **Duplicate globals found by the same link:** `pc_emu64_frame_*` (7
  counters) and `s_tlut_first_word` were defined in BOTH the restored
  legacy files and `pc/src/aurora_platform.cpp` (which defines them for
  both renderers; `pc_emu64_frame_*` are declared `extern` in
  `pc/include/pc_platform.h`, `s_tlut_first_word` is declared
  `extern "C"` in `emu64.c:3960`). The legacy definitions were deleted;
  the `aurora_platform.cpp` ones are kept.

### Build commands and results
- Build dir is `build/legacy-gl` (separate from the existing aurora build
  dir `build/relwithdebinfo`), generator **Unix Makefiles** (ninja is NOT
  installed in this VM — `which ninja` returns nothing, `dpkg -l
  ninja-build` shows `un` — despite the Stage 4 note saying it was
  installed; the apt approval in that run timed out and the package never
  landed), `cmake -S. -B build/legacy-gl -G "Unix Makefiles"
  -DCMAKE_BUILD_TYPE=RelWithDebInfo -DNOOKERY_RENDERER=legacy-gl`, then
  `cmake --build build/legacy-gl --target acgc -j2`.
- **Configure now succeeds** — the original Stage 4 RmlUi blocker is
  resolved ("Configuring done", "Generating done"). Fetches (RmlUi,
  ImGui, sqlite amalgamation) downloaded into `build/legacy-gl/_deps/`.
- **Build errors fixed in sequence:**
  1. `borealis/src/ui/menu_bar.cpp:10: imgui.h: No such file or directory`
     (at 22%) — fixed by linking `imgui` to `borealis_ui` (PRIVATE).
  2. `legacy_gl.cpp`: `typedef void* SDL_GLContext` in
     `legacy_gl_imgui.hpp` conflicted with SDL3's
     `typedef struct SDL_GLContextState* SDL_GLContext` — fixed by
     including `<SDL3/SDL_video.h>` instead of redeclaring.
  3. `legacy_gl_rmlui.cpp:31`:
     `RmlUi/Backends/RmlUi_Platform_SDL.h: No such file or directory` —
     wrong include path; correct is `<RmlUi_Platform_SDL.h>` /
     `<RmlUi_Renderer_GL3.h>` (Backends dir is on the include path).
  4. `g_renderInterface` / `g_systemInterface` "not declared in this
     scope" — pointer globals used the class types before declaration;
     fixed with forward declarations.
  5. `'input' has not been declared` throughout `SystemInterface_GL` —
     `input` is `aurora::input`, visible inside Aurora's
     `namespace aurora::rmlui` but not at global scope; fixed with
     `namespace input = aurora::input;` alias.
  6. `Rml::Log::Message` passed a `Rml::String` as format argument —
     fixed to printf form.
  7. `RenderInterface_GL3` constructor compiles shaders, so
     `RmlGL3::Initialize()` must run before `new RenderInterface_GL()`
     — reordered (with an `operator bool()` check), and shutdown
     reordered to delete the render interface before
     `RmlGL3::Shutdown()`.
  8. SDL event watch return type: `SDL_EventFilter` is
     `bool (*)(void*, SDL_Event*)` — changed `imgui_event_watch` from
     `int` to `bool`, returning true.
  9. **glad symbol collision at link** (see glad note above) — fixed
     with `RMLUI_GL3_CUSTOM_LOADER="rmlui_gl_loader.h"`.
  10. `cannot find -lsqlite3` at link — `aurora_core` links the plain
      name `sqlite3` but the `sqlite3` target is only created inside
      Aurora's GX block; fixed with the sqlite3 provision block above.
  11. 6 undefined GX symbols (above) — implemented in
      `legacy_gl_gx.c`.
  12. Duplicate globals `pc_emu64_frame_*` / `s_tlut_first_word` —
      legacy definitions deleted (kept in `aurora_platform.cpp`).
  13. `aurora::texture::unregister_replacements` /
      `reload_replacement_directory` undefined — `acgc_texture_replacements.cpp`
      excluded from the legacy build; API stubbed in `legacy_gl.cpp`.
- **Build result: SUCCESS — `bin/Nookery` links.** Full rebuild
  (reconfigure + build, `-j2`, ~11 min, mostly recompile after the
  `CMakeLists.txt` change): `[100%] Built target acgc`, binary
  `build/legacy-gl/bin/Nookery` (ELF 64-bit x86-64, 254,267,208 bytes,
  with debug info), shaders copied to `bin/shaders/` by the post-build
  step. No link errors remain; the 6 GX symbols, the duplicate globals,
  and the texture-replacement symbols are all resolved as described
  above.

### Remaining open items (Stage 5)
- UI rendering (RmlUi/ImGui) in the legacy-gl build — implemented, but
  **runtime correctness cannot be verified on this VM (no disc image)**;
  also untested: ImGui/RmlUi interaction with the real prelaunch menu,
  glass-filter degradation (renders as no filter), runtime-texture
  mipmaps (plain texture instead), ImGui/game input double-delivery
  while the debug overlay is open, first prelaunch frame clearing black.
- **Aurora regression check:** configure verified 2026-12-02 in a fresh
  Unix Makefiles dir (`cmake -S. -B build/aurora-check -G "Unix Makefiles"
  -DCMAKE_BUILD_TYPE=RelWithDebInfo -DNOOKERY_RENDERER=aurora` →
  "Configuring done", "Generating done", exit 0). Full aurora build
  also **succeeded** (`cmake --build build/aurora-check --target acgc
  -j2` → `[100%] Built target acgc`, `build/aurora-check/bin/Nookery`,
  296,371,544 bytes). The aurora path is untouched by the legacy-gl
  work, as designed. Note the pre-existing aurora build dir
  `build/relwithdebinfo` uses Ninja, which is not installed in this VM,
  hence the separate dir.
- macOS build — blocked (no macOS host here).
- Gameplay test — blocked (no GAFE01 disc image here).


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
- UI rendering (RmlUi/ImGui) in the legacy-gl build — implemented in
  Stage 5; runtime correctness still unverified (no disc image), see
  Stage 5 open items.

## Stage 5 follow-up — macOS codesign failure (2026-12-02)

Danny's Mac mini build (Mid 2011, Monterey, clang-20) reached [4769/4770]
— everything compiled and linked — then failed at the last step, the
post-build ad-hoc codesign:

    Nookery.app: code object is not signed at all
    In subcomponent: .../Nookery.app/Contents/MacOS/shaders/default.vert

Cause: the Stage 5 CMake copied the TEV shaders to
`$<TARGET_FILE_DIR:acgc>/shaders`, which on macOS is
`Contents/MacOS/shaders` — the bundle's code directory. codesign treats
files there as code objects that must be signed, and a `.vert` text file
cannot be signed. Upstream avoids this: `res/` goes to
`Contents/Resources/res` on Darwin (`ACGC_RESOURCE_DEST`). The 125
`ld: warning: object file ... built for newer macOS version (13.1) than
being linked (12.0)` lines in the same log are harmless noise from the
nod library.

Fix (commit on `legacy-gl-restore`, pushed to the fork as a snapshot):
- CMake: on Darwin, copy shaders to
  `$<TARGET_BUNDLE_CONTENT_DIR:acgc>/Resources/shaders`; other platforms
  unchanged (`$<TARGET_FILE_DIR:acgc>/shaders`).
- `pc/legacy-gl/legacy_gl_gx_tev.c` `load_shader()` now tries, in order:
  CWD-relative `shaders/<file>`, `pc_platform_base_path("shaders/<file>")`
  (executable directory, SDL_GetBasePath), and
  `pc_platform_base_path("../Resources/shaders/<file>")` (macOS bundle
  Resources). `pc_platform.h` was already included via
  `legacy_gl_gx_internal.h`.
- Verified on Linux: reconfigure + incremental `cmake --build
  build/legacy-gl --target acgc` → `[100%] Built target acgc`.
- Danny's side: `git pull` on the `legacy-gl-restore` branch, re-run
  configure, rebuild (incremental — only the TEV file relinks, minutes
  not hours), then run. The macOS codesign step itself is only verifiable
  on his Mac.
- Follow-up (same day): the rebuild STILL failed at codesign on the same
  file. The log proved the fix was live — the copy now went to
  `Contents/Resources/shaders` and the TEV file had recompiled — but the
  stale `Contents/MacOS/shaders/` directory from the first build was
  still in the bundle, and copy_directory never removes the old location.
  Immediate fix on his Mac: `rm -rf
  build/relwithdebinfo/bin/Nookery.app/Contents/MacOS/shaders`, then
  re-run the build. Repo fix (same commit as this note): the shader
  post-build step now `rm -rf`s `$<TARGET_FILE_DIR:acgc>/shaders` before
  copying, so the stale directory can never survive a rebuild.
- macOS build — blocked (no macOS host).
- Gameplay test — blocked (no GAFE01 disc image).


## Gameplay test — sound works, no video (2026-12-02)

Danny booted the game from his CISO: the game runs (boot completes,
archives mount, trademark screen, sound plays) but the screen stays
black. The uploaded log (acgc-20261202-171832.log, 130 lines) contains
no errors, warnings or GL failures at all, and ends at "bootloader
end" — gameplay logs nothing per frame, so the log alone cannot tell
whether frames run or geometry is submitted. F3 debug overlay did not
open for him (on macOS F3 is Mission Control by default; Fn+F3 is the
workaround — unconfirmed whether he tried it).

Diagnostic added (commit on `legacy-gl-restore`, pushed to the fork):
`ac_aurora_end_frame` now logs a `legacy-gl frame stats` line every 300
frames (~5s at 60 FPS) with FPS, GX draw calls, emu64 commands,
triangles, vertices, display lists and cull visible/rejected counts
(`FrameLog`, category acgc::video). Triangles 0 = the game submits no
geometry; triangles > 0 with a black screen = draws are discarded in
the GL path. Danny's side: pull, rebuild, run the game ~10 seconds,
send the new log.
Result from Danny's run (log pasted 2026-12-02 17:44 EST): frames run at
58.6–60.1 FPS with geometry submitted — first sample 251 draw calls /
250 triangles (trademark frame), then a steady 38 draw calls / 38
triangles, then 111/47 — so the game is NOT stuck and NOT failing to
draw; the draws are discarded in the GL output stage. The 125 `built
for newer macOS version (13.1)` linker lines are harmless warnings from
the nod disc library (built for 13.1, app targets 12.0); the app must
NOT be retargeted to 13.1 or it would stop running on Danny's 12.7 Mac.

Next diagnostic (pushed to the fork): the stats line now appends a GL-
state summary from `pc_gx_frame_diagnostics()` (in legacy_gl_gx.c,
declared in legacy_gl.h): framebuffer binding, offscreen-FBO flag,
viewport, scissor box + scissor-test state, and the GX clear colour.
A non-zero `fbo=` means draws go into the offscreen (mouse-cursor) FBO
instead of the window; a zero-size `vp=` or tiny scissor means they are
clipped away; if both look normal, the fault is in fragment output
(TEV shader alpha/texture). Danny's side: pull, rebuild, run ~10s,
send the new log. Linux build verified after the change (the first
attempt failed to compile: `size_t` undeclared in legacy_gl.h — fixed
by including `<stddef.h>`).

GL-state result from Danny's run (log pasted 2026-12-02 17:57 EST):
`gl: fbo=0 offscreen=0 vp=0,0,1366x768 scissor=0,2,1366x766
scissor_test=1 clear=0.20,0.30,0.56,0.00` on the first sample, then
clear=0,0,0,0. So the output path is NOT the fault: draws go to the
default framebuffer, viewport and scissor cover the full window, and
the clear runs with the game's colour. The draws reach the screen but
produce no visible pixels — the fault is in the vertex/fragment side
(projection/modelview uniforms, texture contents, TEV/alpha output, or
depth). Static checks done and clean: begin_frame enables write masks
and clears colour+depth; the TEV uber shader, variant cache and
per-group uniform uploads look correct; the flush/draw path and the
SDL GL context (3.3 core, double-buffered, 24-bit depth) are fine.

Canary test (pushed to the fork, TEMPORARY — remove after diagnosis):
clear forced to magenta in `pc_gx_begin_frame`, and `default.frag`
early-returns solid green for every fragment, bypassing the whole
TEV/alpha/fog chain. Readout: black = clear/swap broken; magenta =
clear works but no fragments reach the screen (vertex/projection/
depth/program side); green shapes on magenta = fragments reach the
screen, fault is in TEV/alpha/texture output. Danny's side: pull,
rebuild, run, report the screen colour (no log needed).

Linux build note: this VM lost several -dev packages in a restart
(dbus/dbus.h, Xcursor.h, Xfixes.h, GL/glx.h). The os-intent replay
held the apt lock, so the needed headers were restored from the local
archive cache with `dpkg -i` (libdbus-1-dev + xml-core, libxcursor-dev,
libxi-dev, libxinerama-dev, libxkbcommon-x11-dev, libxrandr-dev,
libxss-dev, libxxf86vm-dev, libxfixes-dev, libxrender-dev, libxtst-dev,
libgl-dev, libglx-dev). Some are left in "unpacked" (unconfigured)
dpkg state for missing deps — harmless for building, since only the
header files matter.

Correction from Danny (2026-12-02 18:19 EST): he has NEVER seen the
prelaunch menu on any build — not just the game. That reframes the bug:
it is not the game draws, it is presentation itself. Nothing the app
draws ever reaches the screen, including the RmlUi menu (its own
renderer, own shaders) and the forced magenta clear. The canary result
is therefore "black", but note the canary's magenta was only in the
glClearColor call — the stats line still reported the game's clear
colour (0.20,0.30,0.56), so it could not prove the canary binary was
running. The canary now also sets g_gx.clear_color to magenta, so the
stats line shows clear=1.00,0.00,1.00,1.00 when the canary is live.

Ruled out by reading SDL3's vendored source: Aurora's SDL_Renderer is
created but never presented in the legacy-gl build (aurora::end_frame
and imgui::render are all inside #ifdef AURORA_ENABLE_GX, which is
off), so the renderer is NOT painting black over the GL content. The
Cocoa GL path also looks right in source: Cocoa_GL_CreateContext does
not require the SDL_WINDOW_OPENGL flag, setWindow: attaches the
context to the window's plain (non-layer-backed) content view, and
SwapWindow flushes the current context's buffer.

Next diagnostic (pushed to the fork): the stats line now appends a
present-path summary from `pc_legacy_gl_present_diagnostics()` (in
legacy_gl.cpp, declared in legacy_gl.h): the SDL renderer's name (if
any) on the window, the window flags (OPENGL bit), whether a GL
context is current on this thread, whether it is ours, whether the
current window is ours, and the pending GL error. Danny's side: pull,
rebuild, run ~10s, send the new log.

Present-diagnostics result (Danny's run, 2026-12-02 ~18:31 EST):
`present: renderer=opengl win_flags=0x2222 (later 0x2022 — window lost
focus) opengl_flag=1 ctx_current=1 ctx_is_ours=1 cur_win_is_ours=1
gl_err=1286` on every sample, 60 FPS, 165–289 triangles. The headline
is `gl_err=1286` = GL_INVALID_FRAMEBUFFER_OPERATION: every GL operation
that touches the framebuffer (clear, draws, RmlUi) is being rejected
because a framebuffer is incomplete — that is why nothing ever shows.
The rest of the line exonerates the context and window: the OPENGL
flag IS set (SDL's renderer creation sets it), and our GL context is
current on the right window. Also learned from Danny: the window is a
normal window with a title bar (1366x768, not fullscreen); double-click
from Finder shows the black window with no sound (the invisible menu
is waiting for a disc selection he cannot see); launching from the CLI
with the CISO path boots the game with sound. Caveat on 1286:
PC_GL_CHECK is a no-op unless PC_GL_DEBUG is defined, so the error
flag is never cleared mid-frame — but 1286 in every sample across
thousands of frames means it is generated repeatedly, i.e. per frame,
and the per-frame framebuffer operations all target the default
framebuffer. One more caveat, noted in the reply: the canary's magenta
clear colour is overwritten every frame by the game's GXSetCopyClear,
so the stats line cannot prove the canary binary is live from
clear=1.00,0.00,1.00,1.00 — the canary result stands on the black
screen despite the magenta clear call. Next diagnostic (building,
Linux-verified): `pc_gx_frame_diagnostics()` now also logs
`fb_status=0x%04X` from glCheckFramebufferStatus(GL_FRAMEBUFFER):
0x8CD5 = complete, 0x8219 = the default framebuffer does not exist
(no drawable), anything else = the bound framebuffer is incomplete
for that reason. That one number settles whether the default
framebuffer itself is broken.

Linux build note (again): another VM replacement at ~18:17 wiped the
-dev headers restored earlier. Reinstalled the same set from the local
archive cache in one `dpkg -i` (libdbus-1-dev, xml-core, libxcursor-dev,
libxi-dev, libxinerama-dev, libxkbcommon-x11-dev, libxrandr-dev,
libxss-dev, libxxf86vm-dev, libxfixes-dev, libxrender-dev, libxtst-dev,
libgl-dev, libglx-dev). Also fixed a compile error in the new code:
this SDL version has no SDL_RendererInfo/SDL_GetRendererInfo — the
renderer name comes from SDL_GetRendererName().

fb_status result (Danny's run, 2026-12-02 ~18:47 EST):
`fb_status=0x8219` on every sample = GL_FRAMEBUFFER_UNDEFINED — the
default framebuffer does not exist: the GL context has no drawable on
this window. That fully explains the black screen and the persistent
1286 (every clear/draw is rejected because there is no framebuffer to
draw into). Everything else is exonerated again: context current and
ours, right window, OPENGL flag set, renderer=opengl.
What the vendored SDL3 source says about the drawable: the
NSOpenGLContext's drawable is established by [NSOpenGLContext update],
which SDL runs once at context creation (via setWindow: in
Cocoa_GL_MakeCurrent) and again only when ScheduleContextUpdates runs
— i.e. on window move/resize/display-change events
(SDL_cocoawindow.m:1185,1252,2214,2664,2698,2891,3141) — or after a
swap if the dirty flag is set. Nothing re-runs it during steady
frames. The window is shown before pc_legacy_gl_init creates our
context, but the first display may not have happened yet in that same
run-loop turn, so that one update can fail silently and the drawable
stays invalid forever. Ruled out as the view-damager: the Metal
renderer attempt — SDL_render_metal.m checks MTLCreateSystemDefaultDevice
FIRST and fails before touching the view if there is no Metal device,
and Cocoa_Metal_CreateView only adds a subview (it does not replace
the content view), so a failed Metal attempt cannot layer-back the
content view. The setWantsLayer:TRUE in SDL_cocoawindow.m is only for
the OpenGL ES/EGL path, not this build. Zero-code test for Danny:
drag the window by its title bar (move) or drag a corner (resize)
while the game runs — both trigger ScheduleContextUpdates. If the
picture appears, the cause is the stale initial drawable update and
the fix is to force that update after the window is displayed.

Resize/move test result (Danny's run, 2026-12-02 ~18:54 EST): moving and
resizing the window did NOT fix it — fb_status stays 0x8219. The resize
itself registered (viewport followed: 1366x768 -> 1254x872, and the game
logged "Render size" changes), so SDL's ScheduleContextUpdates path
runs, but the drawable never materializes. The stale-update theory is
dead: the drawable is fundamentally missing, not stale.
Next probe (building, Linux-verified — the .mm is Apple-only so it is
absent from the Linux binary by design): pc/legacy-gl/
legacy_gl_macos_diag.mm, wired into pc_legacy_gl_present_diagnostics()
once, on the first stats sample. It reads the ground truth from AppKit
via SDL_PROP_WINDOW_COCOA_WINDOW_POINTER (this SDL has no SDL_syswm.h;
WM info moved to window properties): the NSWindow's content view class,
wantsLayer, layer class, subview count, any Metal subview, the current
NSOpenGLContext and whether its view is the content view, plus the CGL
virtual screen and renderer id. When the framebuffer is incomplete it
attempts a repair — un-layer-back the content view, remove orphaned
Metal subviews, re-attach the current context's view and update it —
and reports fb_before/fb_after. CMake: enable_language(OBJCXX) + the
.mm added to the acgc target under if(APPLE) in the legacy-gl block.
If the repair works, Danny will see the canary (magenta clear, green
fragments) — that is the presentation working; the canary is then
reverted in the next change.

Fix attempts (2026-12-02 ~19:18 EST, in response to Danny: fix it, don't
just log it). Two changes, one push, so a single pull/rebuild/run tests
both; the stats log still reports which one took effect.
1. Force the software SDL renderer in the legacy-gl build
(pc/src/aurora_main.cpp, before aurora_initialize, guarded by
NOOKERY_RENDERER_LEGACY_GL): SDL_SetHint(SDL_HINT_RENDER_DRIVER,
"software"). Aurora's SDL_Renderer is never presented in this build
(its present path is GX-gated; ImGui uses our own GL backend), so a
software renderer is harmless — and it means no second GL context is
ever created on the window. The leading theory for the missing drawable
is the two GL contexts (Aurora's renderer context + ours) fighting over
the one NSView. get_sdl_renderer() is only used by Aurora's imgui.cpp
(init + the GX-gated render path), so nothing in the legacy build needs
an OpenGL renderer. If this works, the stats line will show
renderer=software and fb_status=0x8CD5 from the first sample.
2. Drawable repair loop (pc/legacy-gl/legacy_gl.cpp,
pc_legacy_gl_begin_frame, Apple-only): run the macOS probe's repair
(un-layer-back the content view, drop orphaned Metal subviews,
re-attach the current context's view, update it) at the start of each
frame until the default framebuffer is complete, capped at 600 frames.
The probe itself still runs once at frame 300 for the report. If the
repair takes effect, the screen should change mid-run (magenta first —
the canary — then the game once the canary is reverted).

Build breakage caused by the probe wiring (2026-12-02 ~19:35 EST):
enabling OBJCXX at the top level made CMake compile SDL's .m files
with -std=gnu++20, which clang rejects for Objective-C
(SDL_camera_coremedia.m failed). Fixed the same day: the probe now
lives in its own subdirectory (pc/legacy-gl/CMakeLists.txt) with
enable_language(OBJCXX) scoped there, built as a small static library
legacy_gl_macos_diag linked into acgc; the top level only does
add_subdirectory(pc/legacy-gl) under if(APPLE). Linux build verified
clean after the fix (the subdir is never added on Linux).

OBJCXX scoping fix did NOT unbreak Danny's build (2026-12-02 ~20:16
EST): same SDL_camera_coremedia.m error after pulling the scoped fix.
Cause: CMake's language enablement is sticky in the build directory —
once enable_language(OBJCXX) ran at the top level, the build dir keeps
compiling SDL's .m files as OBJCXX (clang++ -std=gnu++20 -x
objective-c++ ... -x objective-c) across reconfigures even though the
call is gone from CMakeLists.txt and the subdir scoping is correct.
Remedy given to Danny: first try deleting only
build/relwithdebinfo/CMakeCache.txt and reconfiguring with the clang-20
command (ninja should reuse the existing .o files and only rebuild the
affected ObjC files); if that rebuilds everything or fails, wipe the
whole build/relwithdebinfo and reconfigure + rebuild from scratch
(hours on 2 cores). The Aurora internal.hpp submodule fix is in the
source tree, so it survives either wipe. Lesson: never
enable_language(OBJCXX) (or any new language) at the top level of this
repo; a poisoned build dir is the price, and only a fresh build dir (or
cache wipe) clears it.

CORRECTION — the OBJCXX scoping/stale-state theories were both wrong
(2026-12-02 ~23:02 EST): Danny did a FULL wipe + fresh configure +
rebuild and the SDL .m error STILL occurred at [310/4772]. A fresh
build dir has no stale state, and the scoped subdirectory still runs
enable_language(OBJCXX) during configure — the language is enabled
build-wide at generate time, so SDL's .m files still compile as
OBJCXX. The cache-wipe/full-wipe advice was therefore wrong too; that
rebuild was wasted. The actual fix: remove OBJCXX from the build
entirely. The probe is now pure Objective-C
(pc/legacy-gl/legacy_gl_macos_diag.m — blocks, __block, no C++
constructs; the .mm also had an invalid `__block char[64]` array that
would not have compiled). No enable_language call at all: OBJC is
already enabled build-wide by SDL's own .m files. The orphaned .mm was
removed from the local tree; the fork still carries a copy because
snapshot pushes cannot delete files — it is unreferenced by any
CMakeLists and must be removed in a real git push. The .m itself cannot
be compile-checked on Linux (Apple-only, excluded there); it uses only
the OBJC language SDL already compiles in this exact build, so the
remaining risk is low, but it is unverified until Danny's build runs.

CORRECTION 2 — the .m probe broke configure (2026-12-02 ~23:19 EST):
after wiping all build files, Danny's fresh configure failed at
generate with CMAKE_OBJC_COMPILE_OBJECT / ARCHIVE_CREATE /
ARCHIVE_FINISH unset — CMake could not set up Objective-C compiling
at all. The .m was the only new thing in the fresh configure, so it
is the prime suspect, but that is not proven: if the configure still
fails after this change, the fault is in SDL's own OBJC setup and the
full configure log is needed. The probe is now plain C
(pc/legacy-gl/legacy_gl_macos_diag.c): it talks to AppKit through the
Objective-C runtime (objc_msgSend with explicit casts, class_getName
instead of NSString, pthread_main_np instead of blocks/dispatch), so
the build needs NO OBJC/OBJCXX language support for this file. The
.m was deleted locally; the fork still carries the orphaned .mm and
.m (snapshot pushes cannot delete files) — both unreferenced. The .c
cannot be compile-checked on Linux (Apple-only headers); it uses only
well-known runtime APIs, but it is unverified until Danny's build
runs.

One-line probe fix (2026-12-02 ~23:44 EST): the plain-C probe failed
to compile on Danny's Mac at [714/4772] — CGLGetVirtualScreen takes
two arguments (ctx, GLint *screen) and returns a CGLError, but the
code called it with one argument as if it returned the screen number
(same bug was in the .mm, never compiled on macOS, so it was never
caught). Fixed to pass &scr and check the return. The deprecation
warnings on CGLGetVirtualScreen/CGLGetParameter are harmless (the
whole legacy GL path uses deprecated OpenGL on macOS). This run also
proved the plain-C rewrite fixed the configure: the build reached
[714/4772], past SDL and everything that failed before.

Link fix (2026-12-03 ~09:30 EST): the build compiled fully but the
final link failed with undefined CGLGetCurrentContext /
CGLGetParameter / CGLGetVirtualScreen. The probe calls those CGL
functions directly (not through glad, which only loads GL entry points
at runtime), and nothing linked the OpenGL framework. Fixed by adding
"-framework OpenGL" to legacy_gl_macos_diag's link libraries
(Apple-only; the framework link is not exercised by the Linux build).
Danny's next rebuild resumes at the link step.

Probe readout + stronger repair (2026-12-03 ~09:40 EST): Danny's run
with snapshot bbec80cd finally exercised the two real fixes.
renderer=software confirms fix 1 worked (no second GL context), and
the probe showed a healthy view: contentView=SDL3View, wantsLayer=0,
no subviews, no Metal subview, context current with a view set. But
fb_status stayed 0x8219 — the repair (setView + update, ~300 attempts
by frame 300) did NOT create a drawable. Two changes: (1) the stats
line's present_state buffer was only 256 bytes, which cut the probe
summary off mid-field (ctxViewIsCV) and hid fb_before/fb_after/
repaired — enlarged to 768 in pc/src/aurora_main.cpp; (2) the repair
now calls clearDrawable on the context before setView + update, which
detaches the broken drawable so a fresh one is established. If the
framebuffer is still missing after this, the full probe line will show
whether the context is attached to a different view (ctxViewIsCV) and
whether the reset changed anything (fb_after).

BREAKTHROUGH — the black screen is fixed (2026-12-03 ~10:00 EST):
Danny's run with snapshot 69dd11dc showed "[legacy-gl] drawable fixed
after 1 frame(s)" and fb_status=0x8CD5 (complete) on every sample.
The clearDrawable step was the key: the earlier run (setView +
update only) left fb_after=0x8219, while adding clearDrawable before
setView + update fixed the drawable on the very first frame. The
software renderer (fix 1) and the full probe line (768-byte buffer)
also confirmed: renderer=software, ctxViewIsCV=1, vscreen=0,
renderer=0x01021b06. Danny saw the canary — green outlines of the
actual game on magenta, and the prelaunch menu appeared when run
without a disc. The canary is now REVERTED (real clear colour in
pc_gx_begin_frame, TEV/alpha/fog chain restored in default.frag), so
the next run should show the real game. The drawable repair loop stays
in place as a safety net: it stops calling the probe once the
framebuffer is complete, so it costs nothing after frame 1. The
frame-stats / present / macos diagnostics stay in place too until
gameplay is verified.

Visuals after the black-screen fix (2026-12-03 ~10:20 EST):
Danny's screenshot from the title screen shows textures rendering
(cherry-blossom tree, station building, characters all textured) but
the ground is completely missing and black angular shards float where
surroundings should be. Audit (read-only, no files changed) found the
core draw code diffs clean against 0.9.3, and ranked the causes:
1. 16-bit CI textures (GX_TF_C14X2, 0xA) had NO decode anywhere: emu64
   texconv_tile had no G_IM_FMT_CI branch for 16-bit (so the converted
   buffer was never written), and the renderer's decode_gc_texture had
   no C14X2 case (so it uploaded as transparent black). Objects using
   alpha-compare vanish entirely (the ground); objects without it
   render as opaque black shards. This gap existed on 0.9.3 too.
2. Texture-cache partial-hash false hit (stale/wrong image).
3. The new GXBeginIndexed path mis-drawing a class of geometry.
4. Stale GL program after RmlUi/ImGui (demoted: stable, not flickering).
5. A 64-bit emu64 pointer/size issue feeding the renderer (out of scope).
Fix implemented for (1): emu64 texconv_tile now passes raw BE CI16
texels through (mirroring CI8/CI4), and the renderer gains
decode_C14X2 (4x4 blocks, 16bpp, BE u16, index = val & 0x3FFF per
Aurora's own C14X2 handling in extern/aurora/lib/gx/texture.cpp,
guarded to the 256-entry palette), C14X2 in gc_format_bpp (16), the
TLUT gates extended to C14X2 via a new is_ci_format() helper, and a
capped stderr log of C14X2 uploads so Danny's Terminal shows whether
format 0xA is actually used. If the ground still does not reappear
and no C14X2 lines appear, the next step is (3): force GXBeginIndexed
to fall back to the direct path.

Resize breaks the drawable again (2026-12-03 ~12:15 EST):
Danny: resizing the window makes everything go black again. Cause: the
drawable repair loop stopped after its first success (s_drawable_ok),
but a resize destroys the drawable again and nothing re-ran the repair.
Fix: the loop in pc_legacy_gl_begin_frame is now persistent — it checks
glCheckFramebufferStatus every frame and re-runs the probe (clearDrawable
+ setView + update) whenever the default framebuffer is incomplete.
Steady-state cost is one status query per frame; the repair only runs
while the framebuffer is broken. A 600-consecutive-failure cap stops the
loop if the repair genuinely cannot fix it (logs once), and the counter
resets on every success. The probe itself only repairs when the
framebuffer is incomplete, so re-running it is safe.

Indexed-path fallback (2026-12-03 ~12:45 EST):
Danny's full run (acgc-20261203-124321.log) shows NO "[legacy-gl] tex
upload C14X2" lines at all, and the ground/surroundings are still
missing with black shards. That kills the C14X2 theory IF the binary
is current (still to confirm via git log — if the pull did not bring
in f3003271/2b740e28, the fix was never in the binary and the missing
log lines prove nothing). The remaining prime suspect is the new
GXBeginIndexed path (H3): pc_draw_preprocessed_geometry routes most
1tri/2tri/1quad geometry through it, and it cannot be validated
against 0.9.3. The flush logic traces correct on paper (draw_pending
memmoves the batch's verts to buffer start before the indexed
glDrawElements, so the 0-based indices match), but that is not proof.
Diagnostic: pc_draw_preprocessed_geometry now returns false at the
top, forcing all geometry through the 0.9.3-proven direct
GXBegin/GXEnd path in draw_1tri_2tri_1quad. If the surroundings come
back, the indexed path has a real bug; if not, the fault is elsewhere
(H2 cache false hit, H5 emu64 pointer/size). Remove the forced return
once the indexed path is validated or fixed. NOTE: this commit is
built but NOT YET PUSHED — push only after Danny confirms the pull
brought in the C14X2/resize fixes, so the two questions do not get
muddled.

Force-opaque diagnostic (2026-12-03 ~13:36 EST):
Danny ran the direct-path build and reports "same thing" — ground
still missing, black shards still there (screenshot 13:35). H3 is dead
IF that binary is current (36d6a1df — still to confirm via git log).
That leaves the fragment side: if the ground/shards' textures decode
to alpha=0, the alpha compare discards them (invisible ground) or
they show as flat black (shards), while textured objects (trees,
signs) render fine. Diagnostic: default.frag now forces prev.a = 1.0
before the alpha compare, making everything opaque. Readout: ground
appears (textured or even black) = texture-alpha problem, then log
texture uploads to find which format/palette decodes transparent;
ground still missing = geometry/culling, not fragments. Remove the
forced alpha once the real cause is found. NOTE: this change is built
but NOT YET PUSHED — push only after Danny confirms he ran the H3
build (36d6a1df at the top of git log), so the two tests do not get
muddled.

Vertex/culling audit + CULLDL no-op (2026-12-03 ~14:00 EST):
Danny ran the force-opaque build (shader copied by hand) and the
ground is STILL missing, though the picture changed (text now has
opaque red backgrounds, tree billboards show square edges, shards
are small coloured triangles). So the forced alpha is live AND the
ground is not an alpha/fragment problem — it is geometry. The
force-opaque (prev.a = 1.0) is REVERTED in this change so the picture
is clean for the next test; the shader re-copy is automatic this
time because emu64.c changed and the target relinks (POST_BUILD
copies the shaders on relink).
A read-only audit of the vertex-data and culling path (vs 0.9.3)
verified as correct: seg2k0 segmented-address resolution, command
bit layouts (Gvtx/Gtri1/Gculldl/Gmoveword), the Vtx struct and
dl_G_VTX loading, set_position delivery, the CULLDL math and the
matrices (renderer gets the same projection_mtx via GXSetProjection;
aspect agrees at 0.75 on 1366x768), and the Gfx 16-byte slots with
the _GBI_GET_POINTER sidecar. One cosmetic bug noted (not the cause):
the Vertex.flag bitfield layout does not match the G_CULL_* constants
(bits 8-13), so the dl_G_CULLDL debug log prints wrong bitfield
names; culling itself is unaffected (it uses the u16 flag + constants).
Ranked causes: (H-A1) CULLDL wrongly culls the ground's display list
— the only mechanism that can remove a whole object; its math is
right but its inputs are unverified (a stale orthographic HUD
projection left active when the ground's perspective CULLDL runs,
or a bad vstart/vend range). (H-A2) dl_G_DL validation silently
skips a DL whose pointer resolves to garbage. (H-A3/B1) ground
vertices load from a wrong address (32-bit truncation via the
_GBI_GET_POINTER w1 fallback, or a bad segment base) — garbage
positions explain both the missing ground and the garbled coloured
triangles. (H-B2) shared/nonshared misclassification: vertices
pre-transformed by a stale matrix at load. (H-B3) packed quad/tri
index mis-extraction (weakest; byte-identical to 0.9.3).
Test order: (1) this change — dl_G_CULLDL is a no-op (early return
at emu64.c:5421). If the ground appears, CULLDL was the culprit;
then log mask/vstart/vend and the first vertex's clip coords on the
cull path to see why. (2) If the ground is still missing, log
vertex_address + resolved pointer + first positions in dl_G_VTX
(H-A3/H-B1). (3) Only then the AFLAGS_FORCE_VTX_FLAG_COPY flip
(H-B2) and the set_position4 index log (H-B3).

Vertex/DL logging (2026-12-03 ~15:00 EST):
Danny ran the CULLDL no-op build: ground STILL missing, and the
stats line proves the test was live (cull visible/rejected 0/0 —
nothing is being culled). So H-A1 (CULLDL) is DEAD. The CULLDL
no-op stays in place for now (harmless; it only draws off-screen
objects too) and will be removed once the real cause is found.
Remaining suspects from the audit, in order: (H-A2) dl_G_DL
validation silently skips a DL whose pointer resolves to garbage;
(H-A3/B1) vertex data loaded from a wrong address (32-bit
truncation via the _GBI_GET_POINTER w1 fallback, or a bad segment
base) — garbage positions explain both the missing ground and the
garbled coloured triangles; (H-B2) shared/nonshared
misclassification (vertices pre-transformed by a stale matrix);
(H-B3) packed quad/tri index mis-extraction (weakest).
This change adds capped logging only (no behaviour change):
- dl_G_DL: logs the first 10 rejections (NULL work_ptr, or a bad
  first opcode) with the target address and first opcode.
- dl_G_VTX: logs the first 50 vertex loads with the source address,
  the resolved pointer, n, v0, and the first vertex's raw position
  (ob[0..2]). A truncated pointer (low 4 GiB) or wild/zero first
  positions on the ground's loads, standing out against the good
  loads (trees, characters), is the smoking gun for H-A3.
Readout: no DL REJECT lines and all VTX LOAD lines sane = vertex
data is fine, so the fault is H-B2 (stale matrix at load) or H-B3
(bad indices) — next test is the AFLAGS_FORCE_VTX_FLAG_COPY flip.

VTX log result + AFLAGS_FORCE_VTX_FLAG_COPY test (2026-12-03 ~16:45 EST):
Danny's VTX LOAD log (50 loads) is clean and decisive:
- All pointers are valid full 64-bit addresses (0x106ffxxxx and
  0x1068dxxxx), addr == ptr in every line — no truncation, so H-A3
  (vertex data from a wrong address) is DEAD.
- No DL REJECT lines at all — no display lists are being skipped,
  so H-A2 is DEAD.
- The first positions are sane: small coordinates (hundreds to
  ~3000) for characters/objects (loads #1-24), and large coordinates
  with y=640 or y=800 and x/z spanning 0-10240 for the ground/
  terrain (loads #26-49) — the ground's vertices ARE loaded and look
  right. One oddity: loads #25/#34/#43/#50 reload the same address
  0x1061c42e0 (n=8) whose first vertex is (0,0,0); probably a shared
  origin/placeholder buffer, not yet implicated.
- The screenshots confirm the picture: trees, MAP sign, characters
  and text render, but the ground is still a blue void and there are
  tall thin vertical slabs (walls/fences at odd angles) — consistent
  with vertices landing in the wrong place, not with missing data.
Remaining suspects: (H-B2) shared/nonshared misclassification —
when G_TEXTURE_GEN is on, dl_G_VTX forces flag=MTX_SHARED and
pre-transforms the vertex by the CURRENT position_mtx at load; if
the matrix changes before the draw, the vertex is stale (wrong
place). (H-B3) packed quad/tri index mis-extraction (weakest).
This change tests H-B2: the flag-forcing condition in dl_G_VTX is
changed so the flag is always copied from the N64 vertex data
instead of being forced to SHARED (aflags[] cannot be set here:
aflags_c::operator[] returns by value and set() is a no-op unless
AFLAGS_DEBUG is defined), and NONSHARED vertices are transformed
at draw time by the then-current matrix. Readout: ground appears (correctly placed)
= the forced-SHARED pre-transform was the problem; ground still
missing/wrong = H-B3 (bad indices) or the matrix stack itself.
The CULLDL no-op, the direct-path fallback and the VTX/DL logging
stay in place for this test (they were already live in the last
run, so the only new variable is the flag copy).

H-B2 test result + revert (2026-12-03 ~17:15 EST):
Danny ran the flag-copy build: ground STILL missing. So H-B2
(stale matrix at vertex load) is DEAD. The flag-copy is reverted
here (back to forcing SHARED, the 0.9.3 behaviour) — leaving it in
would only add noise, and it activates set_position's in-place
transform path for NONSHARED vertices, which mutates the stored
position and could double-transform a vertex drawn more than once.
Also checked while investigating: the renderer's quad->triangle
index buffer is correct (0,1,2, 0,2,3 per quad), so the ground
being drawn as quads is not the conversion. Ruled out so far:
C14X2 textures, indexed geometry, alpha/fragment, CULLDL, DL
validation skips, vertex data from a wrong address, stale matrix
at load. Remaining: H-B3 (packed quad/tri index mis-extraction —
weakest, code identical to 0.9.3), the deferred-pending draw path,
or a strip/fan handling difference. Danny is (fairly) asking
whether it is worth continuing; the next step is his call.

H-B3 index logging (2026-12-03 ~17:25 EST):
Danny chose to keep going. H-B2 is dead and reverted (back to
forcing SHARED). The quad->triangle index buffer was verified
correct (0,1,2, 0,2,3), and the Gquad0/Gtri1 struct layouts were
re-checked against the N64 big-endian command format and the
little-endian bitfield allocation — both look right on paper.
This change adds capped logging only (no behaviour change beyond
the H-B2 revert): dl_G_TRI1 logs the first 10 triangles and
dl_G_QUAD logs the first 10 quads, each with the raw command words
(w0/w1) and the extracted indices. The ground is likely drawn as
quads while trees/characters are triangles, so if the quad index
extraction is wrong the ground is garbled while triangles are
fine. Readout: a bad v3 (or any index > 31, the vertex-buffer
size) on the QUAD lines, with the TRI1 lines sane, is the smoking
gun for H-B3; all indices sane = the indices are fine, so the
fault is in the transform at draw time or the renderer's deferred
draw path — next step is logging the positions set_position
passes to the GL.

## ROOT CAUSE FOUND — inverted backface-cull mapping (2026-12-03 evening)
Danny sent his CISO, and Muse can now run the game on Linux
(Xvfb + Mesa OpenGL 4.5, SDL_AUDIODRIVER=dummy — the VM has no
audio device and the game stalls at the trademark without one).
The bug reproduces exactly on Linux: same 50 VTX loads, same
~250 triangles, same missing ground. The title screen is drawn
mostly via dl_G_TRIN (packed 5-bit indices), which is why no
TRI1/QUAD lines ever appeared — H-B3 (index extraction) is dead:
the POLY_GET macros match the Gtrin bitfield struct exactly.
Disabling backface culling entirely (g_pc_model_viewer_no_cull=1)
made the ground appear on Linux — so the ground's triangles ARE
submitted, but they are backface-culled. Root cause:
emu64::cullmode() default branch (aflags SET_CULLMODE==0) inverted
the N64->GX cull bits (N64 BACK -> GX FRONT, N64 FRONT -> GX BACK).
N64 and GL front faces agree in NDC (both CCW), so the inversion
culled the faces the game wants shown. The ground is drawn with
G_CULL_BACK, so it vanished; trees/characters are drawn without
culling (or with a mode that survives), so they still rendered.
Fix (emu64.c, cullmode()): direct mapping — N64 BACK -> GX BACK,
N64 FRONT -> GX FRONT, both -> GX_CULL_ALL, neither -> NONE.
Verified on Linux with culling enabled: title screen shows the
ground, dirt path, cliffs, trees, station and characters. The
H3 forced-direct-path fallback and the CULLDL no-op were then
removed (both diagnostics dead — indexed path and CULLDL
exonerated), and the ground still renders with the indexed path
and CULLDL restored (cull stats 7/2, triangles ~242). The
force-opaque change was already reverted; the H-B2 flag-copy was
already reverted. Remaining diagnostics in the code (remove in a
cleanup pass once Danny confirms on his Mac): the C14X2 upload
log, the VTX/DL/TRI1/QUAD logging, and the frame-stats / present /
macos probe lines. Keep the drawable repair loop (it fixed the
black screen) and the C14X2 decode fix (genuine, even though the
title screen does not use that format). The Linux test path is:
Xvfb :99, SDL_AUDIODRIVER=dummy, ./Nookery "<ciso>", screenshot
with `DISPLAY=:99 import -window root`. Danny no longer needs to
pull/rebuild for each test — Muse runs the game here.
