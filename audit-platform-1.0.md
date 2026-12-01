# Nookery 1.0 platform-layer audit — SDL-era → Aurora

- **Repo:** flyngmt/Nookery (formerly ACGC-PC-Port)
- **Master audited:** `1295ed19` ("Fix DT on villager fishing bobbers", v1.0.0, Aurora backend)
- **Legacy baseline:** `origin/legacy-v0.9.3` (commit `4099d246`, "Version 0.9.3")
- **Date:** 2026-12-01. No source files modified, nothing built.
- **Method:** `git ls-tree`/`git show`/`git grep` on both branches, plus reading
  `pc/include/pc_platform.h` (both branches), `pc/src/aurora_*.cpp`,
  `pc/src/pc_audio.c`, `pc/src/acgc_*.cpp`, root `CMakeLists.txt` /
  `CMakePresets.json`, and `platforms/`.

## Caveats

- **`extern/aurora` and `extern/borealis` are git submodules and are EMPTY
  (unpopulated) in this checkout** (`git submodule status` shows `-` prefix).
  Aurora's internal implementation therefore cannot be inspected here. The
  Aurora API surface below is derived from the headers the game includes
  (`<aurora/aurora.h>`, `<aurora/dvd.h>`, `<aurora/event.h>`,
  `<aurora/gfx.h>`, `<aurora/main.h>`, `<aurora/input.hpp>`,
  `<aurora/pad.hpp>`, `<aurora/texture.hpp>`, `<aurora/rmlui.hpp>`,
  `<aurora/imgui.h>`, `<aurora/binding.hpp>`) and from the actual call sites.
- **`libs/dolphin/` is Dolphin SDK source used as decomp/reference material**
  (it is referenced by `configure.py` for matching original GC objects and as
  include paths). It is **not** listed in the root `CMakeLists.txt`; the
  Dolphin APIs the game calls (GX, PAD, VI, OS, AR, DVD, CARD, AI) are
  provided at runtime by the Aurora library targets (`aurora::gx`,
  `aurora::vi`, `aurora::pad`, `aurora::os`, `aurora::dvd`, `aurora::card`,
  `aurora::mtx`, `aurora::si`, `aurora::core`, `aurora::main`) plus the
  host-side implementations in `pc/src/aurora_platform.cpp` and
  `pc/src/aurora_vi.cpp`. Do not assume a function in `libs/dolphin/src/`
  is the one linked into the PC build. **Open flag:** `ARGetBaseAddress`,
  `OSSetErrorHandler`, `GBAGetProcessStatus`, `OSGetResetCode` are defined
  in *both* `pc/src/aurora_platform.cpp` and `libs/dolphin/src/*` — harmless
  only if Aurora compiles a subset of `libs/dolphin/`; confirm once the
  submodules are populated.
- The legacy branch is **32-bit-only**: `pc_platform.h` has
  `#error "This project must be compiled as 32-bit"` if
  `UINTPTR_MAX != 0xFFFFFFFF`. Master drops that check (64-bit migration
  is the subject of a separate audit).

## Architecture in 1.0 (three layers)

```
Game code (src/, decomp) ──calls──> Dolphin APIs (GX/PAD/VI/OS/AR/DVD/CARD/AI/MTX)
                                        │  implemented by Aurora lib targets
                                        │  + pc/src/aurora_platform.cpp (OS/AR/GX-thread bits,
                                        │    cache, alarms, GBA stubs, bcmp)
                                        │  + pc/src/aurora_vi.cpp (VI retrace callbacks)
                                        ▼
Aurora host (extern/aurora, SDL3-based): window, events, frame, backends, DVD open
                                        │
                                        ▼
SDL3 (direct use remains — see "SDL in 1.0" below) + OS (stdio, std::thread, std::filesystem)
```

`pc/src/aurora_main.cpp` owns `main()`. `pc/src/acgc_*.cpp` is the new
port-owned layer (settings, input profiles, controller ports, disc
validation, texture replacements, game editor/pointer, UI via RmlUi/ImGui).
`borealis` (`extern/borealis`) provides config registry, file I/O, logging,
crash handling and CLI parsing.

## Headline findings

1. **SDL was NOT fully removed in 1.0.** SDL2 → SDL3, and SDL3 is now used
   in two places: (a) *directly* by the game, for audio
   (`pc/src/pc_audio.c`: `SDL_OpenAudioDeviceStream`, callback) and for
   input/event types (`SDL_Event`, `SDL_Scancode`, `SDL_FingerID`,
   `SDL_GetBasePath`, `SDL_GetTicksNS`); (b) *underneath* Aurora, which is
   SDL3-based (`AURORA_SDL3_PROVIDER: vendor` in `CMakePresets.json`).
   What Aurora replaced is the *platform* use of SDL: window creation,
   GL context, event pump, gamepad enumeration, display-mode/fullscreen
   handling.
2. **`pc_platform.h` shrank from an SDL2/GL header to a thin contract.**
   Legacy (136 lines): `#include <SDL.h>`, `<glad/gl.h>`, globals
   `SDL_Window* g_pc_window`, `SDL_GLContext g_pc_gl_context`, 32-bit
   `#error`. Master: no SDL/GL includes at all (only a comment noting
   `SDL_GetBasePath`), same config macros/globals, plus new
   `pc_platform_next_gci` / `pc_platform_user_path` /
   `pc_platform_base_path` / `pc_platform_flush_file` and widescreen
   helpers. The four legacy functions `pc_platform_init`,
   `pc_platform_shutdown`, `pc_platform_swap_buffers`,
   `pc_platform_poll_events` are **still declared but have no definition
   and no callers anywhere in the tree on master** — dead declarations.
3. **The entry point moved from `pc_main.c` to `aurora_main.cpp`.**
   Legacy: `main()` in `pc_main.c` did `SDL_Init`, `SDL_CreateWindow`,
   GL context, `SDL_PollEvent` loop, then `boot_main()`. 1.0:
   `main()` in `pc/src/aurora_main.cpp` parses CLI, loads settings
   (`acgc::load_settings`, incl. legacy `settings.ini` migration),
   builds an `AuroraConfig`, calls `aurora_initialize()`, opens the disc
   with `aurora_dvd_open()`, loads assets (`pc_assets_init()`), then
   `ac_entry()` + `boot_main()`. The per-frame pump is
   `ac_aurora_begin_frame()` / `ac_aurora_end_frame()` (see below),
   which are called from the game's `JW_BeginFrame()` / `JW_EndFrame()`
   (`src/static/jsyswrap.cpp:323-366`). Auto window size at startup is
   probed via the SDL video subsystem (`SDL_InitSubSystem(SDL_INIT_VIDEO)`,
   `SDL_GetDesktopDisplayMode`, `SDL_GetDisplayUsableBounds`) before
   Aurora init.
4. **Audio is the clearest "reusable independently" piece**: `pc_audio.c`
   survives on master with the same public API (`pc_audio_*` in
   `pc_platform.h` is unchanged) and the same lock-free SPSC ring buffer;
   only the SDL2 API was ported to SDL3
   (`SDL_OpenAudioDevice` → `SDL_OpenAudioDeviceStream`). One structural
   change: the dedicated producer thread is **gone** —
   `pc_audio_start_producer_thread()` is now a no-op, because the SDL3
   stream callback (`pc_audio_callback`) drives `pc_audio_process_frame()`
   on SDL's audio thread until the requested amount is satisfied.
   It does not touch Aurora or GX.
5. **DVD/disc is split three ways in 1.0**: Aurora owns opening the disc
   image (`aurora_dvd_open`/`aurora_dvd_close`, `AURORA_ENABLE_DVD`),
   `borealis::disc::inspect`/`verify` (in `pc/src/acgc_disc.cpp`)
   validates the image against a hash catalogue, and the Dolphin `DVD*`
   filesystem the game calls is Aurora's `aurora::dvd`. Legacy
   `pc_disc.c` (CISO/ISO/GCM reader, FST, Yaz0, DOL/REL extraction) and
   `pc_dvd.c` are deleted; their job is now split between Aurora and
   `pc_assets.c` (`aurora_load_dvd_file` — a *local static* helper in
   `pc_assets.c`, not an Aurora API — plus `aurora_load_rom_images`).
6. **ARAM has no `pc_aram.c` any more.** Legacy `pc_aram.c` was a
   `malloc`'d 16 MB buffer (`ARInit`/`ARAlloc`/`ARFree`/`ARStartDMA`).
   In 1.0 the Dolphin `AR*` API is provided by Aurora
   (`config.mem2Size = ARAM_DEFAULT_SIZE` in `aurora_main.cpp`;
   `PC_ARAM_SIZE` (16 MB) macro survives in `pc_platform.h`).
   `pc/src/aurora_platform.cpp` also defines `ARGetBaseAddress()`.
   Nothing in `pc/` allocates ARAM itself any more.
7. **VI is now a stub-shaped shim, not a swap/timing driver.**
   Legacy `pc_vi.c` drove `SDL_GL_SwapWindow` + 60 FPS pacing with
   `SDL_GetPerformanceCounter`. In 1.0 `pc/src/aurora_vi.cpp` (77 lines)
   only counts retraces and fires pre/post-retrace callbacks;
   `VIWaitForRetrace()` just increments counters and invokes callbacks.
   Frame pacing is `apply_frame_limit()` (steady_clock) in
   `aurora_main.cpp` + `aurora_begin_frame()`/`aurora_end_frame()` and
   vsync (`aurora_enable_vsync`).
8. **Input was rebuilt, not ported.** Legacy `pc_pad.c` (SDL
   GameController + keyboard/mouse, one static controller) and
   `pc_keybindings.c` (SDL scancode/button names, `keybindings.ini`)
   are deleted. 1.0 input is `acgc_controller_ports.cpp`,
   `acgc_input_profiles.cpp`, `acgc_legacy_input.cpp`,
   `acgc_game_pointer*.cpp`, `acgc_game_editor*.cpp` on top of Aurora
   events (`AURORA_CONTROLLER_ADDED`/`AURORA_CONTROLLER_REMOVED`,
   `AURORA_SDL_EVENT` carrying the raw `SDL_Event`) and Aurora's
   `aurora::pad`/`aurora/input.hpp`. Keyboard defaults still use
   `SDL_SCANCODE_*`. Hotplug/remap is now a first-class Aurora event,
   not polling.
9. **Settings moved from INI-in-`pc/` to a Borealis registry.**
   Legacy `pc_settings.c` read/wrote `settings.ini` and called SDL
   display-mode/fullscreen functions directly. 1.0:
   `pc/src/acgc_settings.cpp` + `pc/include/acgc/settings.hpp`
   (`UserSettings` with Video/Audio/Input/Enhancements/Backend sections
   on `borealis::config::Registry`), with one-time import of legacy
   `settings.ini`/`keybindings.ini` (searched in the user dir, CWD and
   `SDL_GetBasePath()`). Renderer/vsync/background-input are applied via
   Aurora (`aurora_get_available_backends`, `aurora_enable_vsync`,
   `aurora_set_background_input`).
10. **Threading: SDL threads → `std::thread`, and fake OS threads became
    real.** Legacy `pc_os.c` had *cooperative/fake* threads and message
    queues (no `pthread`, no SDL threads except in audio). 1.0
    `pc/src/aurora_platform.cpp` implements the Dolphin `OS*` thread
    API (`OSCreateThread`, `OSResumeThread`, `OSSuspendThread`,
    `OSJoinThread`, `OSInitMessageQueue`, `OSSend/ReceiveMessage`,
    alarms, mutexes) on top of `std::thread`/`std::mutex`/
    `std::condition_variable`. The audio producer thread remains
    SDL-driven via the SDL3 stream callback.
11. **GX entry points: `pc_gx*` is gone; the game now calls Dolphin GX
    and Aurora implements it.** Legacy `pc_gx.c` / `pc_gx_tev.c` /
    `pc_gx_texture.c` / `pc_gbi_runtime.c` (OpenGL 3.3, ~3,900 lines)
    are deleted. On master the only `pc_gx*` remnant is the diagnostic
    counter `pc_gx_draw_call_count` in `pc_platform.h`. GX calls from
    the game (e.g. `GXSetCopyClear` in `aurora_main.cpp`,
    `GXBegin`/`GXPosition*` in `src/static/libforest/emu64/emu64.c`)
    resolve to Aurora's `aurora::gx` (via `dolphin/gx/GXAurora.h`) —
    this is exactly the interface a restored legacy renderer would have
    to re-implement (see "Implications" at the end).
12. **Stubs mostly dissolved into real implementations.**
    Legacy `pc_stubs.c` (DVD-dir, GBA, OS threads, `VIConfigurePan`,
    `osCont*`, `bcmp`, `vprintf`) is deleted. On master:
    `VIConfigurePan` is a real function in `libs/dolphin/src/vi/vi.c`
    (reference SDK source); `bcmp` is defined in
    `pc/src/aurora_platform.cpp:714`; OS-thread stubs became the real
    `OS*` implementations in `aurora_platform.cpp`; `GBAInit` exists
    both as a stub in `aurora_platform.cpp:686` and in
    `libs/dolphin/src/gba/GBA.c`. No `osCont*` remains.

## Main audit table

Status key: **Aurora** = Aurora library API replaces it · **SDL3-direct** =
still SDL, now SDL3, no Aurora involved · **Reused** = same code/logic,
renderer-independent · **Adapted** = survives with interface changes ·
**Removed** = deleted, no replacement (or replaced by a different layer) ·
**Dead** = declared but unimplemented/uncalled on master.

### Entry point / main loop / window

| SDL-era function / file (legacy) | 1.0 status | Notes |
|---|---|---|
| `main()` — `pc/src/pc_main.c` (405 lines) | **Aurora replacement** — `main()` in `pc/src/aurora_main.cpp` (678 lines) | Parses CLI (`borealis::cli`), loads settings, `aurora_initialize()`, prelaunch UI, `aurora_dvd_open()`, `pc_assets_init()`, `ac_entry()`, `boot_main()`, then `aurora_dvd_close()` / `aurora_shutdown()`. |
| `pc_platform_init()` — `pc_main.c` | **Dead** (declared in `pc_platform.h`, no definition, no callers) | Legacy did `SDL_Init(VIDEO\|GAMECONTROLLER\|AUDIO\|TIMER)`, GL attributes, `SDL_CreateWindow`, `SDL_GL_CreateContext`, glad load. 1.0 equivalent is `aurora_initialize(argc, argv, &AuroraConfig)` with `appName`, `userPath`/`cachePath`, `desiredBackend`, window size, `startFullscreen`, `mem1Size` (256 MB), `mem2Size = ARAM_DEFAULT_SIZE`, `vsync`, `pauseOnFocusLost`, `allowJoystickBackgroundEvents`, log callback, `imGuiInitCallback`. |
| `pc_platform_shutdown()` | **Dead** | Legacy `SDL_DestroyWindow`, `SDL_GL_DeleteContext`, `SDL_Quit`. 1.0: `aurora_shutdown()` (+ `acgc::ui::shutdown()`, `pc_audio_shutdown()`, etc. in `main()` teardown). |
| `pc_platform_swap_buffers()` | **Dead** | Legacy `SDL_GL_SwapWindow`. 1.0: `aurora_begin_frame()` / `aurora_end_frame()` (called from `ac_aurora_begin_frame()` / `ac_aurora_end_frame()` in `aurora_main.cpp`). |
| `pc_platform_poll_events()` | **Dead** | Legacy `SDL_PollEvent` loop in `pc_main.c:168`. 1.0: `aurora_update()` returns `const AuroraEvent*` array; event types `AURORA_NONE/EXIT/PAUSED/UNPAUSED/SDL_EVENT/CONTROLLER_ADDED/CONTROLLER_REMOVED`. Raw SDL events arrive as `AURORA_SDL_EVENT` with `event->sdl` (`SDL_Event`). |
| `pc_platform_update_window_size()` | **Dead** (declared, no definition/callers) | Legacy `SDL_GL_GetDrawableSize`. 1.0: `aurora_get_window_size()` (used by `acgc_game_editor_host.cpp`, `acgc_game_pointer_host.cpp`) and `update_render_size()` in `aurora_main.cpp`; `aurora_get_window()` returns the `SDL_Window*`. |
| `SDL_CreateWindow` / `SDL_GL_*` / glad (`pc_main.c`) | **Aurora replacement** | Window + backend selection are Aurora's (`AuroraConfig.windowWidth/Height`, `desiredBackend`, `aurora_get_available_backends(&count)`). No GL context handling in `pc/` any more; `pc/lib/glad` deleted. |
| `g_pc_window` / `g_pc_gl_context` globals | **Removed** | No `SDL_Window*`/`SDL_GLContext` globals in 1.0 `pc_platform.h`. Window handle available via `aurora_get_window()`. |
| `ac_aurora_begin_frame()` / `ac_aurora_end_frame()` — new in 1.0 | **Aurora** | `aurora_main.cpp:97/145`. Begin: resets widescreen state + per-frame emu64 diagnostics, pumps `aurora_update()`, dispatches events (quit, SDL events → UI/pointer, controller add/remove → `acgc::controller_ports::enforce_single_port()`), `acgc::controller_ports::update()`, `acgc::update_settings()`, `aurora_begin_frame()`; gates game-pointer on `aurora_get_timescale() != 0`. End: UI update, ImGui draw, `aurora_end_frame()`, `pc_emu64_tlut_frame_drained()`, `apply_frame_limit()`. |
| Prelaunch / disc-picker loop | **Aurora + new UI** | `run_prelaunch()` in `aurora_main.cpp` (RmlUi `Prelaunch` document) pumps `aurora_update()` + `aurora_begin_frame()`/`aurora_end_frame()` until launch/quit; disc validated by `acgc::disc::inspect()`. Legacy had no prelaunch UI — it booted straight from CLI/disc scan. |
| `AuroraSetViewportPolicy(AURORA_VIEWPORT_STRETCH)` | **Aurora** | Called once after `aurora_initialize()`; widescreen hor+ logic lives in `pc/src/aurora_widescreen.cpp` (`pc_widescreen_get_aspect_factor`, `pc_widescreen_set_projection/viewport`, `pc_widescreen_get_hud_edge_offset`) — same NOOP markers (`0xAC5701`/`0xAC5700`) as legacy. |

### Input / controllers

| SDL-era function / file (legacy) | 1.0 status | Notes |
|---|---|---|
| `PADInit` / `PADRead` / `PADControlMotor` — `pc/src/pc_pad.c` | **Aurora replacement** — Aurora `aurora::pad` / `dolphin/pad.h` | `PADInit()` still called from `aurora_main.cpp:603` (after `PADSetSpec(PAD_SPEC_5)`), but the implementation is Aurora's, not `pc_pad.c`. `PADRead` is called by `src/static/JSystem/JUtility/JUTGamePad.cpp`. Deleted file: 201 lines, SDL GameController + keyboard/mouse, single static controller. |
| Controller hotplug (legacy: none / re-poll) | **Aurora replacement** — `AURORA_CONTROLLER_ADDED` / `AURORA_CONTROLLER_REMOVED` events | Handled in `ac_aurora_begin_frame()` and `run_prelaunch()` → `acgc::controller_ports::enforce_single_port()` + `acgc::apply_runtime_settings(false)`. Port assignment lives in `pc/src/acgc_controller_ports.cpp`. |
| Controller remapping / profiles | **Rebuilt, not ported** — `pc/src/acgc_input_profiles.cpp`, `pc/include/acgc/input_profiles.hpp`, `pc/src/ui/controller_config.cpp` | Key→button defaults still expressed with `SDL_SCANCODE_*` (`acgc_input_profiles.cpp:9-27`). No `keybindings.ini` runtime format in 1.0 (legacy file imported once at startup, see Settings). |
| `pc_keybindings.c` (load/save/reset, code↔name) | **Removed / adapted** — `pc/src/acgc_legacy_input.cpp` + `pc/include/acgc/legacy_input.hpp` | One-time legacy import: `acgc::prepare_legacy_input(user_path, legacy_input)` searches user dir, CWD, `SDL_GetBasePath()` for `keybindings.ini`. `SDL_GetScancodeName/FromName` and `SDL_GameControllerGetStringFor*` usages are gone with the file. |
| Keyboard/mouse/typing — `pc_typing.c` (`SDL_TEXTINPUT`), `pc_pause_menu.c` | **Removed / rebuilt** | Typing and pause menu are now RmlUi/ImGui UI (`pc/src/ui/*`, `acgc_game_editor.cpp` handles `SDLK_TAB/BACKSPACE/RETURN/arrows` via the forwarded `SDL_Event`). No `SDL_TEXTINPUT` handling in `pc/` on master. |
| Game pointer / mouse — new in 1.0 | **Aurora + SDL3-direct** | `pc/src/acgc_game_pointer*.cpp`, `pc/include/acgc/game_pointer.hpp`, `pc/src/aurora_mouse_cursor.cpp` (`aurora_mouse_cursor*` helpers). Uses `SDL_FPoint`, `SDL_Event`, `SDL_GetWindowFromEvent`, `SDL_GetTicksNS`, `aurora_get_window()`, `aurora_get_window_size()`. |
| Touch controls — new in 1.0 | **SDL3-direct** | `pc/include/acgc/ui/touch_controls.hpp` / `touch_controls_editor.hpp` use `SDL_FingerID`, `SDL3/SDL_touch.h`. No Aurora touch API used. |
| `SDL_GetKeyboardState`, `SDL_GetMouseState` (`pc_pad.c`) | **Removed** | Replaced by Aurora event stream + `acgc` input layer. |

### Audio

| SDL-era function / file (legacy) | 1.0 status | Notes |
|---|---|---|
| `pc_audio.c` — whole file (213 lines) | **Reused, SDL2→SDL3 port** | Survives at the same path; diff is 319 lines changed (mostly API migration). Same public API in `pc_platform.h` (`pc_audio_get_buffer_fill/is_active/set_paused/shutdown/start_producer_thread/mq_init/mq_shutdown`) and same SPSC ring-buffer design. **Renderer-independent: this is the cleanest reusable piece.** |
| `SDL_OpenAudioDevice` / `SDL_PauseAudioDevice` / `SDL_CloseAudioDevice` | **SDL3-direct** — `SDL_OpenAudioDeviceStream`, `SDL_Pause/ResumeAudioStreamDevice`, `SDL_DestroyAudioStream`, `SDL_SetAudioStreamGain`, `SDL_PutAudioStreamData`, `SDL_GetAudioStreamAvailable` | `pc/src/pc_audio.c:54-147`. Spec is `SDL_AUDIO_S16`; comment in file: "SDL3 output for the game's existing software jaudio mixer." No Aurora audio API is used anywhere. |
| `SDL_CreateThread` / `SDL_Atomic*` / `SDL_MemoryBarrier*` (audio producer) | **Removed** | The producer thread is gone: `pc_audio_start_producer_thread()` is a no-op on master ("SDL3 requests mixer output from pc_audio_callback on its audio thread"). The SDL3 stream callback drives `pc_audio_process_frame()` directly. |
| `AIInit` / `AIInitDMA` / `AIStartDMA` / `AIStopDMA` (Dolphin AI API) | **Reused** | Still implemented (game-side `src/static/jaudio_NES/*` + `pc_audio.c`); the AI→SDL bridge is unchanged in shape. |
| `pc_audio_mq_init/shutdown` | **Reused** | Defined in `src/static/jaudio_NES/internal/os.c` on both branches (not in `pc/src/`). |

### VI / frame timing

| SDL-era function / file (legacy) | 1.0 status | Notes |
|---|---|---|
| `pc_vi.c` — `VIInit`, `VIWaitForRetrace`, `VIConfigure`, `VISetNextFrameBuffer`, `VISetPre/PostRetraceCallback`, `VIGetRetraceCount`, `VIGetTvFormat`, `VIGetCurrentLine`, `VISetNextXFB` | **Aurora replacement (shim)** — `pc/src/aurora_vi.cpp` (77 lines) | Only retrace counting + pre/post callbacks remain (`VIWaitForRetrace()` increments counters and fires callbacks; `VIGetRetraceCount/NextField/DTVStatus`, `VISetBlack/NextFrameBuffer`, `VIGetCurrent/NextFrameBuffer` are stubs returning 0/NULL). The swap + pacing job moved to Aurora frame functions + `apply_frame_limit()` (`std::chrono::steady_clock`, 60 Hz) in `aurora_main.cpp`. |
| `SDL_GetPerformanceCounter/Frequency`, `SDL_Delay(1)` frame pacing (`pc_vi.c`, `pc_os.c`) | **Aurora / std::chrono** | `apply_frame_limit()` uses `std::chrono`; `SDL_Delay` survives only in `aurora_platform.cpp:779` (OS sleep helper). |
| `SDL_SetWindowTitle` FPS display (`pc_vi.c`, `pc_texture_pack.c`, `pc_model_viewer.c`) | **Removed** | No FPS-in-title on master. |
| `VIConfigurePan` (was a stub in `pc_stubs.c`) | **Removed (now real, in SDK sources)** | Real implementation exists in `libs/dolphin/src/vi/vi.c:807` (reference material; see caveat). |

### DVD / disc / file I/O

| SDL-era function / file (legacy) | 1.0 status | Notes |
|---|---|---|
| `pc_disc.c` — CISO/ISO/GCM reader, FST, Yaz0, DOL/REL extraction | **Removed — split between Aurora and `pc_assets.c`** | Disc validation now `borealis::disc::inspect/verify` against a hash catalogue (`pc/src/acgc_disc.cpp`, `AcceptedDiscs`, xxHash3-128). Asset extraction now `aurora_load_dvd_file` / `aurora_load_rom_images` (local statics in `pc/src/pc_assets.c`, which also defines local `aurora_aligned_alloc/free` helpers — these `aurora_*` names are **port-local, not Aurora library calls**). |
| `pc_dvd.c` — `DVDOpen/ReadPrio/Read/Close`, `DVDConvertPathToEntrynum` | **Aurora replacement** — `aurora_dvd_open` / `aurora_dvd_close` (host) + Aurora `aurora::dvd` (game-facing `DVD*` API) | Legacy had **zero** SDL calls (plain `fopen/fread/fseek`). `main()` calls `aurora_dvd_open(discFile)` before `pc_assets_init()`; failure → error + `aurora_shutdown()`. `AURORA_ENABLE_DVD` is forced ON in root `CMakeLists.txt:65`. |
| `pc_card.c` — `CARD*` → `save/card_a|b/` files | **Removed — replaced by Aurora `aurora::card` + surviving `pc_m_card.c`** | `AURORA_ENABLE_CARD` forced ON (`CMakeLists.txt:66`). Save logic lives in surviving `pc/src/pc_m_card.c` (1,347-line file, heavily reworked: 1,304-line diff) + new `pc/src/pc_gci.c` / `pc/include/pc_gci.h` (GCI dir helpers). Paths now resolved via `pc_platform_user_path("save/...")` instead of hardcoded relative paths. |
| `pc_platform_user_path` / `pc_platform_base_path` / `pc_platform_next_gci` / `pc_platform_flush_file` — new in 1.0 | **Reused-adapted (Borealis/SDL3)** | Defined in `pc/src/acgc_data.cpp:206/221` (`user_path` uses Borealis data dirs; `base_path` uses `SDL_GetBasePath()` — the one place SDL path handling survives) and `pc/src/aurora_platform.cpp:782/791` (`flush_file`, `next_gci` directory scan). Callers: `pc_m_card.c` (save dirs, legacy GCI import from exe dir). |
| `pc_assets.c` (auto-generated asset loader, 30,683 lines) | **Reused, adapted** | Survives; 195-line diff, mostly the new `aurora_load_dvd_file`/`aurora_load_rom_images` path replacing `pc_disc` extraction. |
| `pc_aram.c` — `ARInit`/`ARAlloc`/`ARFree`/`ARStartDMA` (malloc'd 16 MB) | **Aurora replacement** | Dolphin `AR*` now provided by Aurora (`config.mem2Size = ARAM_DEFAULT_SIZE`; `ARGetBaseAddress()` in `aurora_platform.cpp`). `PC_ARAM_SIZE` macro survives in `pc_platform.h`. No ARAM allocation code in `pc/` any more. |
| `pc_texture_pack.c` — DDS/`.tpc` HD texture packs | **Removed / rebuilt** — `pc/src/acgc_texture_replacements.cpp` + `pc/include/acgc/texture_replacements.hpp` | Legacy used `SDL_GetPerformanceCounter` (timing) and `SDL_PumpEvents`/`SDL_SetWindowTitle` (progress). Replacement is Aurora-texture based (`<aurora/texture.hpp>`); `aurora_main.cpp` calls `acgc::texture_replacements::reload()` before `ac_entry()` and `shutdown()` at exit. |
| `pc_gbi_runtime.c` — `pc_gbi_pack_runtime_ptr` (odd-pointer token table) | **Removed** | Graphics/GBI-runtime concern; belongs with the renderer audit, not the platform layer. No equivalent in `pc/` on master. |

### Settings / config

| SDL-era function / file (legacy) | 1.0 status | Notes |
|---|---|---|
| `pc_settings.c` — `pc_settings_load/save/apply/cycle_resolution` (`settings.ini`) | **Rebuilt** — `pc/src/acgc_settings.cpp` + `pc/include/acgc/settings.hpp` | `UserSettings` (Video/Audio/Input/Enhancements/Backend) on `borealis::config::Registry`. One-time legacy import of `settings.ini` from user dir / CWD / `SDL_GetBasePath()` (`acgc::load_settings`, `SettingsLoadResult.importedLegacy`). Settings UI is now RmlUi (`pc/src/ui/settings.cpp`), not `pc_settings_menu.c` (993 lines, deleted). Note: `pc_settings_load()`/`pc_settings_save()` are still declared in `pc_settings.h` but defined nowhere — dead declarations. MSAA is gone from settings. |
| `SDL_GetDesktopDisplayMode` / `SDL_GetWindowDisplayIndex` / `SDL_GetClosestDisplayMode` / `SDL_SetWindowDisplayMode` / `SDL_SetWindowFullscreen` / `SDL_SetWindowBordered` / `SDL_SetWindowSize/Position` (`pc_settings.c`) | **Aurora replacement** | Display/fullscreen/vsync are Aurora config + runtime settings: `AuroraConfig.startFullscreen`, `aurora_enable_vsync(value)`, `aurora_set_background_input(value)`, `aurora_get_available_backends(&count)` (all called from `acgc_settings.cpp`). Window size defaults come from `automatic_window_dimensions()` when no user value is set. |
| `pc_settings.h` | **Reused (header survives)** | 5-line diff only. |
| `g_pc_time_override` / date / weather override globals | **Reused** | Same globals in both `pc_platform.h` versions; consumed by `pc/src/pc_clock.c` (new file, `pc_clock_minutes()`) and `aurora_main.cpp` CLI parsing. |

### Threading / OS

| SDL-era function / file (legacy) | 1.0 status | Notes |
|---|---|---|
| `pc_os.c` — Dolphin OS replacement (arena, GC-epoch time, **cooperative/fake threads**, message queues, alarms, heap) | **Rebuilt** — `pc/src/aurora_platform.cpp` (818 lines) | Implements the Dolphin `OS*` API for real: `OSCreateThread/Resume/Suspend/Cancel/Detach/Join/IsThreadTerminated/Yield`, `OSInitThreadQueue`, `OSSleep/WakeupThread`, `OSInitMutex/Lock/TryLock/Unlock`, `OSInitMessageQueue`, `OSSend/Receive/JamMessage`, `OSCreateAlarm/Set/CancelAlarm`, `OSEnable/DisableInterrupts`, `DCFlush/Invalidate/Store/ZeroRange`, `OSReport/OSVReport/OSPanic`, `OSGetTime/Count`, `OSGetSoundMode/ProgressiveMode`, `OSGetConsoleType/ResetCode`, `GXSetCurrentGXThread`, `GXAbortFrame`, `GXReadXfRasMetric`, `ARGetBaseAddress`, `GBAInit` stub, `bcmp`. Threading is `std::thread`/`std::mutex`/`std::condition_variable` (`ThreadData`, `run_thread`, alarm scheduler thread, detached). No `pthread`, no `SDL_CreateThread` here. |
| `SDL_GetPerformanceCounter/Frequency` (GC tick base, `pc_os.c`) | **Adapted** | `osGetTime()`/`osGetCount()` in `aurora_platform.cpp:666/669`; timing source is now Aurora/std::chrono based. |
| `pc_misc.c` — HW register arrays, EXI/SI/PPC stubs, `MallocInit`, `sins/coss` | **Removed** | Registers/stubs absorbed into Aurora (`aurora::os`/`aurora::si`) and `aurora_platform.cpp`. `pc_mtx.c` (PPC paired-singles math) is also deleted — replaced by Aurora `aurora::mtx`. |
| `pc_stubs.c` / `pc_stubs_cpp.cpp` | **Removed (dissolved)** | See headline finding 12. `JSUOutputStream::skip` etc. no longer needed. |
| `pc_clock.c` — new in 1.0 | **New** | `pc_clock_minutes()` (declared in `pc_platform.h`). |

### GX / graphics entry points

| SDL-era function / file (legacy) | 1.0 status | Notes |
|---|---|---|
| `pc_gx.c` (2,413 lines, ~118 GX fn defs) / `pc_gx_tev.c` (600) / `pc_gx_texture.c` (921) | **Removed — Aurora replacement** (`aurora::gx`, `dolphin/gx/GXAurora.h`) | OpenGL 3.3 renderer deleted with `pc/lib/glad` and `pc/shaders/`. The game still calls Dolphin GX (`GXBegin`, `GXPosition*`, `GXColor*`, `GXSetCopyClear`, …) from `src/static/libforest/emu64/emu64.c`, `src/game/m_play.c`, JSystem, etc.; those calls now resolve to Aurora's GX implementation. **This is the seam a restored legacy renderer must re-implement** (full inventory in the companion renderer audit). |
| `pc_gx_init` / `pc_gx_begin_frame` / `pc_gx_flush` / `pc_gx_shutdown` | **Removed** | Replaced by `aurora_begin_frame()` / `aurora_end_frame()` (+ `ac_aurora_begin_frame/end_frame` wrappers). |
| `pc_gx_draw_call_count` | **Reused (diagnostic only)** | Still declared in `pc_platform.h`; the only `pc_gx*` symbol left on master. |
| `pc_model_viewer.c` / `pc_profiler.c` / `pc_text_draw.c` / `pc_menu_util.c` / `pc_pause_menu.c` | **Removed / rebuilt** | Model viewer + profiler deleted; text/menu/pause UI rebuilt as RmlUi/ImGui (`pc/src/ui/*`, `pc/src/aurora_debug.cpp`, `pc/include/aurora_debug.h`, `ac_debug_imgui_*`). |
| `pc_gx_internal.h`, `pc_shader_seed.h`, `pc/shaders/default.{vert,frag}` | **Removed** | No shaders in `pc/` on master; shader compilation is Aurora-internal. |

### File survival summary (legacy `pc/src`, 31 files)

| Surviving at same path (5) | Deleted (26) |
|---|---|
| `pc_assets.c`, `pc_audio.c`, `pc_m_card.c`, `pc_nes_fixnes.c`, `pc_save_bswap.c` | `pc_aram.c`, `pc_card.c`, `pc_disc.c`, `pc_dvd.c`, `pc_gbi_runtime.c`, `pc_gx.c`, `pc_gx_tev.c`, `pc_gx_texture.c`, `pc_keybindings.c`, `pc_main.c`, `pc_menu_util.c`, `pc_misc.c`, `pc_model_viewer.c`, `pc_mtx.c`, `pc_os.c`, `pc_pad.c`, `pc_pause_menu.c`, `pc_profiler.c`, `pc_settings.c`, `pc_settings_menu.c`, `pc_stubs.c`, `pc_stubs_cpp.cpp`, `pc_text_draw.c`, `pc_texture_pack.c`, `pc_typing.c`, `pc_vi.c` |

Surviving headers (7 of 19): `pc_assets.h`, `pc_bswap.h`, `pc_diag.h`,
`pc_platform.h`, `pc_save_bswap.h`, `pc_settings.h`, `pc_types.h`.
New in 1.0: `pc/src/aurora_{main,platform,vi,debug,mouse_cursor,widescreen}.cpp`,
`pc/src/acgc_*.cpp`, `pc/src/pc_clock.c`, `pc/src/pc_gci.c`,
`pc/src/ui/*.cpp`, `pc/include/acgc/**`, `pc/include/aurora_debug.h`,
`pc/include/aurora_mouse_cursor.h`, `pc/include/pc_gci.h`,
`pc/include/pc_emu64_geometry_cache.hpp`, `pc/lib/kyureki/`.

## Aurora API surface actually called by the game (1.0)

Derived from call sites in `pc/src` / `pc/include` (submodule empty, so
signatures are as-used, not as-declared). `aurora_*` names in
`pc/src/pc_assets.c` (`aurora_aligned_alloc/free`, `aurora_load_dvd_file`,
`aurora_load_rom_images`, `aurora_free_rel_data`) are **port-local statics,
not Aurora calls** and are excluded here.

| Aurora API | Area | Called from |
|---|---|---|
| `aurora_initialize(argc, argv, &AuroraConfig)` | Lifecycle / window | `aurora_main.cpp:597` (`main`) |
| `aurora_shutdown()` | Lifecycle | `aurora_main.cpp` (all exit paths) |
| `aurora_update()` → `const AuroraEvent*` | Events | `aurora_main.cpp:110,447` (`ac_aurora_begin_frame`, `run_prelaunch`) |
| `aurora_begin_frame()` → bool | Frame | `aurora_main.cpp:140,467` |
| `aurora_end_frame()` | Frame | `aurora_main.cpp:149,475` |
| `aurora_get_window()` → `SDL_Window*` | Window | `acgc_game_pointer_host.cpp:29` |
| `aurora_get_window_size()` | Window | `acgc_game_editor_host.cpp:38`, `acgc_game_pointer_host.cpp:16`, `ui.cpp:132` |
| `AuroraGetRenderSize(&w,&h)` | Window | `aurora_main.cpp:428` (`update_render_size()` feeds `g_pc_window_w/h`) |
| `aurora::window::set_fullscreen(bool)` / `set_window_size(w,h)` / `get_sdl_window()` | Window | `acgc_settings.cpp:390,434`; `ui/prelaunch.cpp:523`, `ui/settings.cpp:91,389` |
| `aurora_get_available_backends(&count)` → `const AuroraBackend*` | Backend select | `acgc_settings.cpp:282` |
| `aurora_enable_vsync(bool)` | Video | `acgc_settings.cpp:400` |
| `aurora_set_background_input(bool)` | Input | `acgc_settings.cpp:408` |
| `aurora_get_timescale()` → float | Timing | `aurora_main.cpp:141` |
| `aurora_get_fps()` → float | Timing/diag | `aurora_debug.cpp:49` |
| `aurora_dvd_open(path)` → bool / `aurora_dvd_close()` | DVD | `aurora_main.cpp:646,655,673,676` |
| `aurora_get_stats()` → `const AuroraStats*` | Diagnostics | `aurora_debug.cpp:77`, `aurora_mouse_cursor.cpp:87` (`queuedPipelines`) |
| `AuroraSetViewportPolicy(AURORA_VIEWPORT_STRETCH)` | Viewport | `aurora_main.cpp` (after init) |
| `AuroraConfig` struct (`appName`, `userPath`, `cachePath`, `desiredBackend`, `windowWidth/Height`, `windowPosX/Y`, `startFullscreen`, `mem1Size`, `mem2Size`, `vsync`, `pauseOnFocusLost`, `allowJoystickBackgroundEvents`, `logCallback`, `logLevel`, `imGuiInitCallback`) | Config | `aurora_main.cpp:580-595` |
| `AuroraEvent` (`type`: `AURORA_NONE/EXIT/PAUSED/UNPAUSED/SDL_EVENT/CONTROLLER_ADDED/CONTROLLER_REMOVED`; fields `sdl` (`SDL_Event`)) | Events | `aurora_main.cpp` event loops |
| `aurora::gx` / `aurora::vi` / `aurora::pad` / `aurora::os` / `aurora::dvd` / `aurora::card` / `aurora::mtx` / `aurora::si` / `aurora::core` / `aurora::main` (CMake targets) | Dolphin API impl | Root `CMakeLists.txt:495-504`; `AURORA_ENABLE_DVD/CARD/RMLUI` forced ON (`:65-67`); `add_subdirectory(extern/aurora)` (`:68`) |
| `<aurora/input.hpp>`, `<aurora/pad.hpp>`, `<aurora/texture.hpp>`, `<aurora/rmlui.hpp>`, `<aurora/imgui.h>`, `<aurora/binding.hpp>`, `<aurora/gfx.h>`, `<aurora/main.h>` | Headers used | `pc/src/*`, `pc/include/acgc/*` |

## SDL in 1.0 — where it still is

SDL was **not** eliminated; the dependency moved from SDL2 (whole-platform)
to SDL3 (targeted + under Aurora). Grep for `SDL` on master (excluding
`pc/lib/fixnes` and `.git`):

| Area | SDL3 use on master | Verdict |
|---|---|---|
| Audio | `pc/src/pc_audio.c`: `SDL_InitSubSystem(SDL_INIT_AUDIO)`, `SDL_OpenAudioDeviceStream`, `SDL_PutAudioStreamData`, `SDL_GetAudioStreamAvailable`, `SDL_Pause/ResumeAudioStreamDevice`, `SDL_SetAudioStreamGain`, `SDL_DestroyAudioStream`, `SDL_GetError` | **Direct SDL3 — no Aurora involved** |
| Events/input | `pc/src/aurora_main.cpp`: `SDL_Event` via `AURORA_SDL_EVENT`, `SDLK_F2` speedhack hotkey; `SDL_GetBasePath()` (legacy settings/input import); `acgc_game_pointer_host.cpp`: `SDL_GetWindowFromEvent`, `SDL_EVENT_WINDOW_*`, `SDL_GetTicksNS`; `acgc_game_editor.cpp`: `SDLK_TAB/BACKSPACE/RETURN/arrows` | **Direct SDL3 types/constants, delivered through Aurora's event pump** |
| Input profiles | `acgc_input_profiles.cpp`, `acgc/input_profiles.hpp`: `SDL_Scancode` key defaults | **Direct SDL3** |
| Touch | `acgc/ui/touch_controls*.hpp`: `SDL_FingerID`, `<SDL3/SDL_touch.h>` | **Direct SDL3** |
| Timing | `aurora_platform.cpp:779`: `SDL_Delay` (OS sleep helper) | **Direct SDL3** |
| Build | `CMakePresets.json:123`: `AURORA_SDL3_PROVIDER: vendor` | Aurora vendors/builds SDL3 itself |
| Comment only | `pc/include/pc_platform.h:95`: "(SDL_GetBasePath)" in a comment on `pc_platform_base_path` | Not a dependency |
| `pc/lib/fixnes` | SDL references inside the NES emulator lib (untouched, out of scope) | Pre-existing |

Net: **anything that restores the legacy renderer must still link SDL3**
(audio, event types, touch, `SDL_GetBasePath`), and Aurora itself brings
SDL3 — there is no SDL-free configuration of the 1.0 platform layer.

## Build system / platforms (1.0)

- **Root `CMakeLists.txt` (696 lines)** replaces `pc/CMakeLists.txt`
  (deleted, 495 lines) as the single build entry. It does
  `add_subdirectory(extern/aurora)` and `add_subdirectory(extern/borealis)`,
  links the `aurora::*` targets above, and compiles the six
  `pc/src/aurora_*.cpp` files plus `pc/src/acgc_*.cpp` / `pc/src/ui/*.cpp`
  into the `acgc` target. Legacy 32-bit toolchains
  (`pc/cmake/Toolchain-linux32.cmake`, `Toolchain-mingw32.cmake`) are deleted.
- **`platforms/` is new in 1.0** (no `platforms/` on legacy):
  `android/` (Gradle app), `freedesktop/` (icons + desktop file),
  `ios/` (`Info.plist.in`, app icons), `macos/` (`Info.plist.in`,
  `Nookery.icns`), `windows/` (`Nookery.ico`, manifest, `.rc.in`).
- **macOS app bundle** (`CMakeLists.txt:515-527`): `Nookery.icns` added as
  a source with `MACOSX_PACKAGE_LOCATION Resources`,
  `MACOSX_BUNDLE TRUE`, bundle name `Nookery`, identifier
  `com.flyngmt.nookery`, version from Borealis, `Info.plist` from
  `platforms/macos/Info.plist.in`; resources go to
  `$<TARGET_BUNDLE_CONTENT_DIR:acgc>/Resources/res`; ad-hoc codesign
  on install (`:599`, `:694-695`) and `aurora_copy/install_runtime_dlls`.
  Presets: `x-macos-ci`, `x-macos-ci-arm64`, `x-macos-ci-x86_64`
  (deployment target 12.0, `AURORA_NOD_PROVIDER: vendor`) — these are
  **CI-only**; per `BUILDING.md`, macOS users build with the generic
  `debug` / `relwithdebinfo` presets. There is no user-facing macOS preset.
  `Info.plist.in` sets `NSHighResolutionCapable`, category
  `public.app-category.simulation-games`, `LSSupportsGameMode`; no
  entitlements, no privacy keys, no minimum-OS key (deployment target
  comes from the preset).
- **`BUILDING.md` / `CMakePresets.json`** are the build entry points;
  `pc/DOCUMENTATION.md` and `pc/tools/gen_shader_seed.py` are gone.

## Implications for restoring the legacy renderer

Renderer-independent and reusable as-is (no GX/Aurora coupling):
`pc_audio.c` (SDL3 audio), `pc_assets.c` (asset loading, modulo the DVD
source), `pc_m_card.c` + `pc_gci.c` (saves), `pc_save_bswap.c`,
`pc_clock.c`, the `acgc_*` settings/input/disc layers, and the
`pc_platform_*` path helpers. The Dolphin OS/AR/VI shims in
`aurora_platform.cpp` / `aurora_vi.cpp` are also renderer-independent.

Must be adapted or replaced: everything that used to call `SDL_GL_*` /
glad (gone), the `pc_platform_init/shutdown/swap_buffers/poll_events`
surface (dead declarations — a restored renderer needs a real window/frame
pump, either by reviving them against Aurora's `aurora_initialize` /
`aurora_begin/end_frame` or by driving Aurora directly as
`aurora_main.cpp` does), and the GX seam itself — the game calls Dolphin
GX, so a legacy OpenGL backend must implement the same GX surface Aurora's
`aurora::gx` currently provides (`GXBegin/End`, vertex submission, TEV,
texture upload, display lists), plus the GBI runtime-pointer handling from
deleted `pc_gbi_runtime.c`. The `pc_gx_draw_call_count` diagnostic is the
only surviving hook into that layer.
