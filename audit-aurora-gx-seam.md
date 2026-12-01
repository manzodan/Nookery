# Aurora GX surface vs legacy OpenGL renderer — seam audit

- **Repo:** `~/workspace/nookery`, master `1295ed19` (v1.0.0, Aurora backend)
- **Legacy baseline:** `origin/legacy-v0.9.3` (`pc/src/pc_gx*.c`, `pc/src/pc_gx_texture.c`)
- **Submodules verified:** `git submodule status` → `5794daa2… extern/aurora (5794daa)`, `8e9427fa… extern/borealis (heads/main)`
- **Date:** 2026-12-01. No source files modified, nothing built.
- **Method:** mechanical scan of `extern/aurora/{include,lib}` (C-linkage definitions in
  `lib/dolphin/gx/*.cpp`, declarations in `include/dolphin/gx/*.h`) vs definitions in
  legacy `pc/src/pc_gx.c` / `pc_gx_texture.c` (via `git show origin/legacy-v0.9.3:…`).
  A definition was counted only when a `GX*` name is followed by a `{` after its
  parameter list (one-liners and multi-line signatures included); header-inline
  functions and macros are listed separately, not counted as linkable definitions.
  Counts therefore differ slightly from the "~150" estimate in
  `audit-legacy-renderer.md` §2.1, which grouped the vertex-format variants.

## 0. Headline numbers

| Surface | Count |
|---|---|
| Aurora C-linkage `GX*` definitions (`extern/aurora/lib/dolphin/gx/*.cpp`) | **271** |
| Aurora `GX*` declarations (`extern/aurora/include/dolphin/gx/*.h` + `aurora/gfx.h`) | **286** |
| Legacy `GX*` definitions (`pc_gx.c` 177 + `pc_gx_texture.c` 23) | **200** |
| In both (same name defined on both sides) | **174** |
| Legacy-only (no Aurora definition) | **26** |
| Aurora-only (no legacy definition) | **97** |
| Aurora-declared but defined **nowhere** in Aurora *or* Nookery `pc/src` | **~10 real functions** (see §2.3; the rest of the 34-name gap is macros/inlines) |

The good news: **174 of the legacy renderer's 200 GX entry points have a same-named
Aurora implementation**, and for the functions that matter the signatures are
identical up to enum-vs-`u32` parameter types (see §2.4). The seam is real and
narrow. The bad news is all in the plumbing around the seam — FIFO vs direct
calls, the texture-object layout, and who owns the frame — not in the function
names.

## 1. Aurora's GX surface, enumerated

Aurora's GX is **three layers**, not one. A restored renderer only has to replace
the first; the other two are Aurora-internal and go away with `aurora::gx`.

### 1.1 Layer 1 — C-linkage Dolphin GX API (`aurora::gx`, 271 definitions)

`extern/aurora/lib/dolphin/gx/*.cpp`, declared in `extern/aurora/include/dolphin/gx/*.h`
(`GXEnum.h`, `GXStruct.h`, `GXManage.h`, `GXGeometry.h`, `GXVert.h`, `GXTev.h`,
`GXTexture.h`, `GXTransform.h`, `GXLighting.h`, `GXPixel.h`, `GXFrameBuffer.h`,
`GXFifo.h`, `GXDispList.h`, `GXDraw.h`, `GXGet.h`, `GXPerf.h`, `GXBump.h`,
`GXCpu2Efb.h`, `GXCommandList.h`, `GXExtra.h`, `GXCull.h`, `GXAurora.h`).
All are `extern "C"` (headers wrap in `extern "C"`; e.g. `GXAurora.h`).
Built as `aurora_gx` (`extern/aurora/cmake/aurora_gx.cmake`), linked by the root
`CMakeLists.txt:498` as `aurora::gx`.

Definitions per file:

| File | Defs | Contents |
|---|---|---|
| `GXVert.cpp` | 52 | Vertex submission (`GXPosition*`, `GXNormal*`, `GXColor*`, `GXTexCoord*`, indexed forms, `GXEnd`, `GXCmd*`, `GXParam*`) |
| `GXTexture.cpp` | 35 | `GXInitTexObj*`, `GXLoadTexObj`, `GXInitTlutObj`, `GXLoadTlut`, `GXGetTexObj*`, `GXInvalidateTexAll`, `GXDestroy*` |
| `GXGet.cpp` | 24 | `GXGet*` queries (projection, viewport, scissor, cull, line/point, light, texobj fields) |
| `GXManage.cpp` | 18 | `GXInit`, `GXFlush`, `GXSetMisc`, `GXSetDrawSync*`, `GXDrawDone*`, `GXSetCopyClear`, `GXSetZTexture` |
| `GXTev.cpp` | 16 | `GXSetNumTevStages`, `GXSetTev*` (op, color/alpha in/op, order, KColor, swap, indirect, direct) |
| `GXFrameBuffer.cpp` | 15 | `GXCopyDisp`, `GXCopyTex`, `GXSetDispCopy*`, `GXSetTexCopy*`, `GXSetCopyFilter`, `GXSetCopyClamp` (no-op) |
| `GXLighting.cpp` | 15 | `GXInitLight*`, `GXLoadLightObjImm`, `GXGetLight*`, `GXInitSpecularDir*` |
| `GXAurora.cpp` | 13 | Aurora extensions: `GXPush/PopDebugGroup`, `GXInsertDebugMarker`, `GXSetViewport/ScissorRender`, `GXSetProjectionFull`, `GXCreate/RestoreFrameBuffer`, `GXClear*`, `AuroraReadback*`, `AuroraSetViewportPolicy`, `AuroraGetRenderSize`, `AuroraGXSync` |
| `GXGeometry.cpp` | 12 | `GXBegin`, `GXBeginIndexed`, `GXSetArray`, `GXSetVtxDesc*`, `GXSetTexCoordGen2`, `GXSetLine/PointSize`, `GXEnableTexOffsets` |
| `GXTransform.cpp` | 12 | `GXSetProjection*`, `GXLoadPos/Nrm/TexMtxImm/Indx`, `GXSetCurrentMtx`, `GXGetProjectionv` |
| `GXPixel.cpp` | 13 | `GXSetAlphaCompare`, `GXSetBlendMode`, `GXSetZMode`, `GXSetColor/AlphaUpdate`, `GXSetFog*`, `GXSetCullMode`, `GXSetZCompLoc`, `GXSetDither`, `GXSetDstAlpha`, `GXSetFieldMode/Mask`, `GXSetPixelFmt` |
| `GXBump.cpp` | 11 | `GXSetTevIndBump*`, `GXSetTevIndRepeat/Tile`, `GXSetTevIndWarp` (bump/indirect) |
| `GXDraw.cpp` | 10 | `GXDrawSphere*`, `GXDrawCube*`, `GXDrawTorus`, `GXDrawCylinder`, `GXDraw*hedron`, `GXProject` |
| `GXFifo.cpp` | 11 | `GXInitFifoBase/Ptrs`, `GXSetCPU/GPFifo`, `GXSaveCPUFifo`, `GXGetFifoPtrs`, `GXGetGPStatus`, `GXEnableBreakPt` |
| `GXCull.cpp` | 5 | `GXSetCullMode` family / cull helpers |
| `GXDispList.cpp` | 3 | `GXBeginDisplayList`, `GXEndDisplayList`, `GXCallDisplayList` |
| `GXExtra.cpp` | 3 | `GXWriteClear`, `GXWriteString`, `GXClearPixMetric`-adjacent extras |
| `GXPerf.cpp` | 2 | `GXReadPixMetric`, `GXClearPixMetric` |
| `GXCpu2Efb.cpp` | 1 | (only `GXSetZScaleOffset`-adjacent; the `GXPoke*/GXPeek*` family is declared but **not** defined — see §2.3) |

### 1.2 Layer 1b — header-inline / macro vertex submission (not linkable symbols)

Aurora does **not** implement most vertex submission as function calls. Under
`TARGET_PC`, `include/dolphin/gx/GXVert.h` declares the `GXPosition*` /
`GXNormal*` / `GXColor*` / `GXTexCoord*` family as ordinary `extern` functions
(defined in `GXVert.cpp`), **except** a few hot paths that are `static inline`
in the non-`TARGET_PC` branch (`GXPosition2f32`, `GXPosition3f32/3s16`,
`GXNormal3f32`, `GXColor4u8`, `GXTexCoord2f32/2s16`, `GXEnd` as a no-op) — those
inline bodies write straight to the emulated write-gather pipe
(`GXWGFifo`, `GXFIFO_ADDR 0xCC008000`). On the PC build the same calls go
through `GXVert.cpp` and the `GX_WRITE_*` macros instead.

The actual transport is the macro layer in `lib/dolphin/gx/__gx.h`:

| Macro | Effect |
|---|---|
| `GX_WRITE_U8/U16/U32/U64/F32` | `aurora::gx::fifo::write_u*` — appends **big-endian-swapped** bytes to the FIFO buffer (`lib/gx/fifo.hpp`: `write_u16/u32/u64/f32` all `bswap`) |
| `GX_WRITE_DATA(data, length)` | Raw `fifo::write_data` memcpy into the FIFO / display-list buffer |
| `GX_WRITE_XF_REG(addr, value)` | Opcode `0x10` + XF address + value |
| `GX_WRITE_RAS_REG(value)` | Opcode `0x61` + 32-bit BP register value |
| `GX_WRITE_CP_REG(addr, value)` | Opcode `0x08` (`GX_LOAD_CP_REG`) + reg + value |
| `GX_WRITE_AURORA(cmd)` | Opcode `0x50` (`GX_AURORA`) + `u16` subcommand — the escape hatch for all Aurora extensions |

So Aurora's GX functions are mostly **thin encoders**: they pack GameCube GX
register writes (CP/XF/BP opcodes, `include/dolphin/gx/GXCommandList.h`:
`GX_LOAD_CP_REG 0x08`, `GX_LOAD_XF_REG 0x10`, `GX_LOAD_BP_REG 0x61`,
`GX_CMD_CALL_DL 0x40`, `GX_AURORA 0x50`) into a byte stream, and a separate
command processor (`lib/gx/command_processor.cpp`, `aurora::gx::fifo::process`)
decodes that stream on the render worker thread. **The legacy renderer, by
contrast, executed the GX call immediately** (state machine + `glDraw*` in
`pc_gx.c`). This is the single biggest architectural difference at the seam:
a restored legacy renderer can keep its immediate-mode design, but it must
consume the *same call sequence* — it cannot reuse Aurora's FIFO stream, and
Aurora's FIFO stream cannot be fed to the legacy renderer.

### 1.3 Layer 2 — `aurora::gx` internal engine (NOT part of the GX seam)

`extern/aurora/lib/gx/*.cpp` / `*.hpp` — `namespace aurora::gx` (and
`aurora::gx::fifo`, `aurora::gx::dl`, `aurora::gx::readback`):

| Component | Public entry points |
|---|---|
| `fifo.{hpp,cpp}` | `fifo::init/shutdown`, `begin_frame/end_frame`, `write_data/u8/u16/u32/u64/f32`, `patch_u32`, `finish_draw`, `publish`, `drain`, `set_draw_done_callback`, `begin/end_display_list`, `in_display_list`, `get_buffer_data/size`, `clear_buffer`; `ProcessingMode::{Drain,Inline,Thread}` (default `Thread` — async render worker) |
| `dl.cpp` | `dl::optimize(const u8* dl, u32 size, desc, fmts)` → merged-triangle `GX_AURORA_DRAW_INDEXED` stream; `Reader`/`DrawCmd` parsing of the FIFO byte stream |
| `command_processor.{hpp,cpp}` | `fifo::process(const u8* data, u32 size)` → `ProcessResult{bytesProcessed, drawDone}`; decodes CP/XF/BP opcodes and all `GX_AURORA_*` subcommands, incl. `GX_AURORA_LOAD_ARRAYBASE` (reads a **u64 host address** from the stream) |
| `gx.{hpp,cpp}` | `gx::initialize/shutdown/update`, viewport/scissor policy (`set_viewport_policy`, `set_logical/render_viewport/scissor`), `populate_pipeline_config`, `GXState` (shadow TEV/light/fog/pixel state structs) |
| `pipeline.{hpp,cpp}` | `create_pipeline(PipelineConfig, RenderTargetLayout)`, `render(DrawData, RenderPassEncoder)`, `queue_surface` |
| `shader.{cpp}, shader_info.{hpp,cpp}` | `build_shader_info(ShaderConfig)`, `validate_shader_config` — WGSL shader specialization from GX state (Aurora's equivalent of `pc_gx_tev.c`) |
| `texture.{hpp,cpp}` | `texture::resolve_static_texture(obj)`, `resolve_static_palette_texture(obj, tlut)`, `resolve_copy_texture(key)`, `texture_source_size`, `invalidate_bindings`, `end_frame/shutdown` |
| `regs.{hpp,cpp}` | GX register shadow state |
| `readback.{hpp,cpp}` | `readback::capture_peeks/capture_copies/get`, `handle_capture_peeks/copies` — async EFB readback behind the `AuroraReadback*` API |
| `attr_fmt.cpp` | Vertex-format / VAT decoding |

None of this is callable from game code and none of it needs a legacy equivalent —
except insofar as the restored renderer must provide the *behaviour* (TEV→GLSL,
texture cache, EFB copy) that these components implement for Aurora.

### 1.4 Layer 3 — Aurora extensions the game actually uses (`GXAurora.h`)

`include/dolphin/gx/GXAurora.h` (C-linkage, defined in `GXAurora.cpp` /
`lib/gx/*`): `GX_AURORA_*` subcommand opcodes (`LOAD_VIEWPORT_RENDER 0x0001`,
`LOAD_SCISSOR_RENDER 0x0002`, `LOAD_PROJECTION_FULL 0x0003`,
`LOAD_ARRAYBASE 0x0010` + attr index, `DEBUG_GROUP_PUSH/POP 0x0020/0x0021`,
`DEBUG_MARKER_INSERT 0x0022`, `LOAD_TEXOBJ 0x0030`, `LOAD_TLUT 0x0031`,
`DESTROY_TEXOBJ/TLUT/COPY_TEX 0x0032–0x0034`, `LOAD_COPY_SRC/DST/DEST
0x0035–0x0037`, `SET_TEX_IMG_PTR 0x0038`, `BEGIN/END_OFFSCREEN 0x0039/0x003A`,
`LOAD_DISP_COPY_SRC 0x003B`, `DRAW_SIZED 0x0040`, `DRAW_INDEXED 0x0041`,
`SET_DRAWS_BLOCKING 0x0042`, `READBACK_CAPTURE_PEEKS/COPIES 0x0050/0x0051`,
`CLEAR 0x0052`, `GX2_SET_POLYGON_OFFSET 0x1000`); functions
`GXPush/PopDebugGroup`, `GXInsertDebugMarker`, `AuroraSetViewportPolicy`,
`AuroraGetRenderSize`, `AuroraGXSync`, `AuroraSetDrawsBlocking`,
`GXSetViewportRender`, `GXSetScissorRender`, `GX2SetPolygonOffset`,
`GXSetProjectionFull`, `GXCreateFrameBuffer`, `GXRestoreFrameBuffer`,
`GXClear`, `GXClearSubrect`, and the async-readback family
`AuroraReadbackCreate/DestroyStream`, `AuroraReadbackCapturePeeks/Copies/Color`,
`AuroraReadbackGet` (with `AuroraReadbackStream` = `u64`, `AuroraReadbackDest`
carrying a `void* dest` written frames later).

**Callers in Nookery's own tree:** `aurora_main.cpp` calls
`AuroraSetViewportPolicy(AURORA_VIEWPORT_STRETCH)` and `GXSetCopyClear`;
`aurora_widescreen.cpp` / `aurora_mouse_cursor.cpp` use `GXSetViewportRender` /
`GXSetScissorRender` / `GXSetProjectionFull` (via `GXAurora.h`). The game/emu64
path does **not** call the `GX_AURORA_*` opcodes directly — they are emitted by
Aurora's own GX functions. A legacy restore therefore does **not** need to
implement the `GX_AURORA` opcode stream, but anything in `pc/` that calls the
`GXAurora.h` functions (viewport policy, render viewport/scissor, projection-full,
readback) needs a legacy equivalent or a stub — see §5.

### 1.5 `aurora::gfx` host API (not GX, but the renderer-adjacent surface)

`include/aurora/gfx.h` (C): `aurora_get_stats()` (`AuroraStats`:
`queuedPipelines`, `createdPipelines`, `drawCallCount`, `mergedDrawCallCount`,
`lastVertSize/UniformSize/IndexSize/StorageSize/TextureUploadSize`),
`aurora_get_fps()`, `aurora_enable_vsync(bool)`, `push/pop_debug_group`.
`include/aurora/gfx.hpp` (`namespace aurora::gfx`, C++20/WebGPU): present targets
(`create/destroy_present_target`, `set_xfb_target`, `present_to`,
`PresentTargetId` = `u64`), `device()/queue()`, `color_format()/depth_format()`,
`sample_count()`, draw-type registration (`register_draw_type` + `DrawCallback`
receiving a `wgpu::RenderPassEncoder`), texture creation
(`new_static/dynamic/render/conv_texture`, `write_texture`), and the texture
structs below. The legacy renderer does not need any of this — it needs the
SDL3 window handle instead (`aurora_get_window()` returns `SDL_Window*`).

### 1.6 VI: split ownership (relevant to the seam)

- **Aurora's `aurora::vi`** (`lib/dolphin/vi/vi.cpp`, `cmake/aurora_vi.cmake`):
  `VIInit`, `VIConfigure`, `VIConfigurePan`, `VIGetTvFormat`, `VIFlush`,
  plus window helpers `VISetWindowTitle/Fullscreen/Size/Position`,
  `VICenterWindow`, `VISetFrameBufferScale`. It does **not** define
  `VIWaitForRetrace`, `VIGetRetraceCount`, `VISetBlack`, `VISetNextFrameBuffer`,
  `VIGetCurrent/NextFrameBuffer`, or the retrace callbacks.
- **Nookery's `pc/src/aurora_vi.cpp`** defines exactly those:
  `VIWaitForRetrace` (increments retrace + `pc_frame_counter`, fires
  pre/post callbacks), `VIGetRetraceCount`, `VIGetNextField` (returns 0),
  `VIGetDTVStatus` (0), `VISetBlack` (no-op), `VISetNextFrameBuffer` (no-op),
  `VIGetCurrent/NextFrameBuffer` (NULL), `VISetPre/PostRetraceCallback`.
  No swap, no pacing, no FPS title — pacing is `apply_frame_limit()`
  (`std::chrono::steady_clock`, 60 Hz) in `aurora_main.cpp` plus
  `aurora_begin_frame()` / `aurora_end_frame()`.

So VI is already backend-independent in 1.0: a restored legacy renderer keeps
`aurora_vi.cpp` untouched and must **not** bring back `pc_vi.c`.

## 2. Diff: legacy vs Aurora

### 2.1 In both — 174 functions

Same name, defined on both sides. The full list (from the scan) is:

`GXAdjustForOverscan`, `GXBegin`, `GXBeginDisplayList`, `GXCallDisplayList`,
`GXClearVtxDesc`, `GXColor1u16`, `GXColor1x8`, `GXColor3u8`, `GXColor4f32`,
`GXColor4u8`, `GXCopyDisp`, `GXCopyTex`, `GXDestroyTexObj`, `GXDestroyTlutObj`,
`GXDisableBreakPt`, `GXDrawDone`, `GXDrawSphere`, `GXEnableBreakPt`,
`GXEnableTexOffsets`, `GXEnd`, `GXEndDisplayList`, `GXFlush`, `GXGetCPUFifo`,
`GXGetGPFifo`, `GXGetGPStatus`, `GXGetFifoPtrs`, `GXGetLightColor`,
`GXGetLightPos`, `GXGetNumXfbLines`, `GXGetProjectionv`, `GXGetTexBufferSize`,
`GXGetTexObjData`, `GXGetTexObjFmt`, `GXGetTexObjHeight`, `GXGetTexObjMipMap`,
`GXGetTexObjWidth`, `GXGetTexObjWrapS`, `GXGetTexObjWrapT`, `GXGetVtxAttrFmt`,
`GXGetYScaleFactor`, `GXInit`, `GXInitFifoBase`, `GXInitFifoPtrs`,
`GXInitLightAttn`, `GXInitLightAttnA`, `GXInitLightAttnK`, `GXInitLightColor`,
`GXInitLightDir`, `GXInitLightDistAttn`, `GXInitLightPos`, `GXInitLightSpot`,
`GXInitTexCacheRegion`, `GXInitTexObj`, `GXInitTexObjCI`, `GXInitTexObjData`,
`GXInitTexObjLOD`, `GXInitTexObjWrapMode`, `GXInitTlutObj`, `GXInvalidateTexAll`,
`GXLoadLightObjImm`, `GXLoadNrmMtxImm`, `GXLoadPosMtxImm`, `GXLoadTexMtxImm`,
`GXLoadTexObj`, `GXLoadTlut`, `GXNormal1x8`, `GXNormal3f32`, `GXNormal3s16`,
`GXNormal3s8`, `GXPixModeSync`, `GXPosition1x8`, `GXPosition2f32`,
`GXPosition2s16`, `GXPosition2s8`, `GXPosition2u16`, `GXPosition2u8`,
`GXPosition3f32`, `GXPosition3s16`, `GXPosition3s8`, `GXPosition3u16`,
`GXPosition3u8`, `GXReadDrawSync`, `GXSaveCPUFifo`, `GXSetAlphaCompare`,
`GXSetAlphaUpdate`, `GXSetArray`, `GXSetBlendMode`, `GXSetChanAmbColor`,
`GXSetChanCtrl`, `GXSetChanMatColor`, `GXSetClipMode`, `GXSetCoPlanar`,
`GXSetColorUpdate`, `GXSetCopyClear`, `GXSetCopyFilter`, `GXSetCullMode`,
`GXSetCurrentMtx`, `GXSetDispCopyDst`, `GXSetDispCopyGamma`, `GXSetDispCopySrc`,
`GXSetDispCopyYScale`, `GXSetDither`, `GXSetDrawDone`, `GXSetDrawSync`,
`GXSetDstAlpha`, `GXSetFieldMask`, `GXSetFieldMode`, `GXSetFog`,
`GXSetFogRangeAdj`, `GXSetGPFifo`, `GXSetIndTexCoordScale`, `GXSetIndTexMtx`,
`GXSetIndTexOrder`, `GXSetLineWidth`, `GXSetMisc`, `GXSetNumChans`,
`GXSetNumIndStages`, `GXSetNumTevStages`, `GXSetNumTexGens`, `GXSetPixelFmt`,
`GXSetPointSize`, `GXSetProjection`, `GXSetScissor`, `GXSetScissorBoxOffset`,
`GXSetTevAlphaIn`, `GXSetTevAlphaOp`, `GXSetTevColor`, `GXSetTevColorIn`,
`GXSetTevColorOp`, `GXSetTevColorS10`, `GXSetTevDirect`, `GXSetTevIndWarp`,
`GXSetTevIndirect`, `GXSetTevKAlphaSel`, `GXSetTevKColor`, `GXSetTevKColorSel`,
`GXSetTevOp`, `GXSetTevOrder`, `GXSetTevSwapMode`, `GXSetTevSwapModeTable`,
`GXSetTexCoordBias`, `GXSetTexCoordGen2`, `GXSetTexCoordScaleManually`,
`GXSetTexCopyDst`, `GXSetTexCopySrc`, `GXSetViewport`, `GXSetViewportJitter`,
`GXSetVtxAttrFmt`, `GXSetVtxDesc`, `GXSetVtxDescv`, `GXSetZCompLoc`,
`GXSetZMode`, `GXSetZTexture`, `GXTexCoord1f32`, `GXTexCoord1s16`,
`GXTexCoord1s8`, `GXTexCoord1u16`, `GXTexCoord1u8`, `GXTexCoord1x8`,
`GXTexCoord2f32`, `GXTexCoord2s16`, `GXTexCoord2s8`, `GXTexCoord2u16`,
`GXTexCoord2u8`, `GXTexModeSync`.

Notes on the "in both" set:

- Most are **no-ops or near-no-ops on at least one side** (e.g. legacy
  `GXSetPixelFmt` / `GXSetFieldMode` / `GXSetClipMode` are no-ops; Aurora's
  `GXSetDispCopyGamma` / `GXSetDispCopyDst` / `GXSetDispCopyFrame2Field` are
  no-ops). "Implemented" here means "a symbol exists", not "the semantics
  match" — TEV, copy, and FIFO semantics must be re-verified per function
  during the restore (Aurora's are the reference behaviour now).
- `GXSetArray` is in this set by name only — its signature changed (see §2.4).
- `GXDrawSphere` is a no-op in legacy and a real primitive-drawing function
  in Aurora (`GXDraw.cpp`); the game never relies on it for gameplay rendering.
- `GXInitFifoBase/Ptrs`, `GXSetCPU/GPFifo`, `GXSaveCPUFifo`, `GXGetFifoPtrs`,
  `GXGetGPStatus`, `GXGetCPU/GPFifo` exist on both sides but mean different
  things: legacy's are no-op stubs around a fake `GXFifoObj`; Aurora's wire
  them into the real FIFO (`GXInit` calls `GXInitFifoBase(&sFifoObj, base,
  size)` + `GXSetCPUFifo` + `GXSetGPFifo`).

### 2.2 Legacy-only — 26 functions (no Aurora definition)

| Function | Aurora status | Live callers in Nookery `src/`+`pc/`? | Disposition for the restore |
|---|---|---|---|
| `GXAbortFrame` | **Declared** (`GXManage.h:25`); defined in Nookery `pc/src/aurora_platform.cpp:649` (empty stub) | Yes — `JFWDisplay.cpp:534`, `libultra/shutdown.c:38` | **Keep the `aurora_platform.cpp` stub; do NOT define in the renderer** |
| `GXReadXfRasMetric` | **Declared** (`GXPerf.h:10`); defined in `aurora_platform.cpp:651` (zeroes outputs) | No | Keep the platform stub; do not define in the renderer |
| `GXSetCurrentGXThread` | **Declared** (`GXFifo.h:19`); defined in `aurora_platform.cpp:646` (returns `OSGetCurrentThread()`) | Yes — `emu64.c:672`, `shutdown.c:35` | Keep the platform definition |
| `GXGetCurrentGXThread` | **Declared** (`GXFifo.h:20`); defined in Aurora's `lib/dolphin/os` (via `OSGetCurrentThread` plumbing) — no `lib/dolphin/gx` definition | Yes — `shutdown.c:29` | Keep as-is (not a renderer function) |
| `GXWaitDrawDone` | **Declared** (`GXManage.h:18`); **defined nowhere** in Aurora or Nookery | **None** | Restore as a no-op, or leave undefined (nothing calls it) |
| `GXGetFifoBase`, `GXGetFifoSize`, `GXGetFifoStatus`, `GXGetFifoLimits` | Declared (`GXFifo.h:28–33`); defined nowhere | None | Restore as trivial stubs returning the `GXFifoObj` fields, or omit |
| `GXInitFifoLimits` | Declared (`GXFifo.h:31`); defined nowhere | None | Stub / omit |
| `GXGetOverflowCount`, `GXResetOverflowCount` | **Not even declared** in Aurora headers | None | Legacy no-ops; restore as no-ops or drop |
| `GXRedirectWriteGatherPipe`, `GXRestoreWriteGatherPipe`, `GXResetWriteGatherPipe`, `GXSaveGPFifo`, `GXSetBreakPtCallback` | Not declared in Aurora headers | None | Legacy no-ops; drop (Aurora's FIFO has no write-gather pipe) |
| `GXSetDrawSyncCallback`, `GXSetTexRegionCallback` | Declared (`GXManage.h:14`, `GXTexture.h:42`); defined nowhere (Aurora's `GXSetDrawDoneCallback` **is** defined, `GXManage.cpp:278`, via `fifo::set_draw_done_callback`) | None | Restore as stubs returning NULL / previous callback, or omit |
| `GXSetVerifyLevel`, `GXSetVerifyCallback` | Not declared in Aurora headers | None | Legacy no-ops; drop |
| `GXInitFogAdjTable` | Not declared in Aurora headers | None | Legacy real function (builds the fog range-adjust table); restore it — `GXSetFogRangeAdj` (in both) depends on the table existing |
| `GXInitTlutRegion` | Not declared in Aurora headers | None | Legacy no-op; drop |
| `GXInvalidateTexRegion` | Declared (`GXTexture.h:43`); defined nowhere | None | Restore as a no-op (legacy was a no-op too) |
| `IsWriteGatherBufferEmpty` | Not declared in Aurora headers | None | Legacy returned 1; drop (no write-gather pipe in the new design) |
| `__GXSetIndirectMask` | Not declared in Aurora headers | **Commented out only** (`emu64.c:564`: `// __GXSetIndirectMask(0);`) | Drop |

Net: of the 26 legacy-only names, **3 are already provided by
`aurora_platform.cpp` and must not be redefined**, 12 are declared-but-undefined
in Aurora with **zero live callers** (safe to stub or omit), and the rest are
legacy no-ops with zero callers — except `GXInitFogAdjTable`, the one real
function in the list.

### 2.3 Aurora-declared but defined nowhere (the other side of the same gap)

34 names appear in Aurora's headers but have no definition in
`lib/dolphin/gx/*.cpp` (and none in Nookery `pc/src`). Classified:

- **Macros / enum constants, not functions:** `GXInitLightShininess` (macro
  → `GXInitLightAttn`), `GXSETARRAY` (macro → `GXSetArray`),
  `GXSetTexCoordGen` (static inline → `GXSetTexCoordGen2`), `GXWGFifo`
  (macro), `GX_DISABLE`/`GX_ENABLE`/`GX_TRUE`/`GX_FALSE` (enum values).
- **Header-inline vertex functions** (non-`TARGET_PC` branch of `GXVert.h`):
  `GXColor1u16`, `GXColor1x16`, `GXNormal1x16`, `GXPosition1x16`,
  `GXTexCoord1f32/1s16/1s8/1u16/1u8/1x16`, `GXParam1*` — on the PC build
  these are ordinary `extern` declarations defined in `GXVert.cpp` **except**
  `GXColor1u32`/`GXColor1x16`/`GXNormal1x16`/`GXPosition1x16`/
  `GXTexCoord1x16`, which are declared in `GXVert.h` and defined in
  `GXVert.cpp` (`GXPosition1x16` at `GXVert.cpp:149`,
  `GXColor1u32` at `:195`) — i.e. most of the "DECL-NOT-DEF" list from a
  naive scan resolves once the `TARGET_PC` branch is accounted for.
- **Genuinely undefined, zero callers in the game:** `GXWaitDrawDone`,
  `GXPeekZ`, `GXPeekARGB` (commented-out declarations in `GXCpu2Efb.h`),
  `GXPokeZ/ARGB/AlphaMode/AlphaUpdate/BlendMode/ColorUpdate/Dither/DstAlpha/ZMode`,
  `GXCompressZ16`, `GXDecompressZ16`, `GXGetFifoBase/Size/Status`,
  `GXInitFifoLimits`, `GXInvalidateTexRegion`, `GXGetTexObjMagFilt`,
  `GXSetTexRegionCallback`, `GXSetDrawSyncCallback`, `GXSetCurrentGXThread`
  (defined in Nookery, not Aurora), `GXGetCurrentGXThread`, `GXAbortFrame`
  (defined in Nookery), `GXReadXfRasMetric` (defined in Nookery).
  The CPU→EFB poke/peek family is the notable hole: Aurora replaces it with
  the async `AuroraReadback*` API (§1.4). A legacy restore that wants
  synchronous `GXPeekZ`/`GXPokeZ` semantics must implement them itself
  (e.g. via `glReadPixels` after a flush) — nothing in the game currently
  calls them, so this is optional.

### 2.4 Aurora-only — 97 functions (no legacy definition)

Grouped:

| Group | Functions |
|---|---|
| Full SDK coverage Aurora has that legacy never implemented | `GXGetTexObjAll/LODAll`, `GXGetTexObjBiasClamp/EdgeLOD/LODBias/MaxAniso/MaxFilt/MaxLOD/MinFilt/MinLOD/Tlut/UserData`, `GXGetTexObjWidth/Height/Fmt`, `GXGetViewportv`, `GXGetVtxAttrFmtv`, `GXGetVtxDesc/Descv`, `GXGetCullMode`, `GXGetLineWidth`, `GXGetPointSize`, `GXGetScissor`, `GXGetLightAttnA/AttnK/Dir`, `GXGetFifoPtrs`, `GXInitTexObjBiasClamp/EdgeLOD/Filter/LODBias/MaxAniso/MaxLOD/MinLOD/Tlut/UserData`, `GXInitTlutObjData`, `GXInitSpecularDir/HA`, `GXLoadPosMtxIndx`, `GXLoadNrmMtxIndx3x3`, `GXSetProjectionv`, `GXSetTevIndBumpST/BumpXYZ/IndRepeat/IndTile`, `GXSetTexCoordCylWrap`, `GXSetVtxAttrFmtv`, `GXSetFogColor`, `GXSetZScaleOffset` |
| Aurora extensions (`TARGET_PC` / `GXAurora.h`) | `GXBeginIndexed`, `GXSetProjectionFull`, `GXSetViewportRender`, `GXSetScissorRender`, `GXSetDispCopyFrame2Field`, `GX2SetPolygonOffset`, `GXCreateFrameBuffer`, `GXRestoreFrameBuffer`, `GXClear`, `GXClearSubrect`, `GXPush/PopDebugGroup`, `GXInsertDebugMarker`, `GXDestroyCopyTex`, `GXDestroyTlutObj` |
| Real GX primitives legacy stubbed as no-ops | `GXDrawCube`, `GXDrawCubeFace`, `GXDrawCylinder`, `GXDrawDodeca`, `GXDrawIcosahedron`, `GXDrawOctahedron`, `GXDrawSphere1`, `GXDrawTorus`, `GXGenNormalTable`, `GXProject` |
| FIFO/command-stream plumbing | `GXCmd1u8/u16/u32/u64`, `GXParam1f32/s16/s32/s8/u16/u32/u8`, `GXParam3f32`, `GXParam4f32`, `GXWriteClear`, `GXWriteString`, `GXPokeAlphaRead`, `GXReadPixMetric`, `GXClearPixMetric` |
| Internal `__GX*` helpers (Aurora's `__gx` shadow state) | `__GXFlushTextureState`, `__GXSendFlushPrim`, `__GXSetDirtyState`, `__GXSetGenMode`, `__GXSetMatrixIndex`, `GXSetTevIndBumpST` (above), `__GXSetSUTexRegs`, `__GXSetVAT`, `__GXSetVCD`, `__GXUpdateBPMask` |

The genuinely Aurora-only set is the SDK-completeness getters/setters, the
`GX_AURORA` extensions, and the `__GX*` internals. Note the counts in §0 come
from the final scan (definition = name followed by `{` after its parameter
list, one-liners and multi-line signatures included); an earlier pass that
missed `void GXDrawDone(void) {}`-style one-liners undercounted the legacy
side, which is why the §2.1 "in both" list (174) is the authoritative one.
**A legacy restore
does not need any of the 97** unless the game calls them — and the game
doesn't (see §2.3: zero callers for the undefined ones; the defined
Aurora-only getters are SDK completeness, not game requirements). The
restore's obligation is the 174 + the small legacy-only remainder in §2.2.

### 2.5 Signature comparison (same name, both sides)

All signatures below are as-declared (Aurora headers) vs as-defined (legacy).
`u32` vs enum-typed parameters are ABI-identical (enums are `int`-sized);
`void*` vs typed-pointer parameters are ABI-identical. Only the rows marked
**CHANGED** matter.

| Function | Aurora | Legacy | Verdict |
|---|---|---|---|
| `GXInit` | `GXFifoObj* GXInit(void* base, u32 size)` | `void* GXInit(void* base, u32 size)` | Same width (pointer); return type differs in name only. Caller is `JUTGraphFifo.cpp:20` (`mFifo = GXInit(mBase, mSize)`) — works with either |
| `GXBegin` | `void GXBegin(GXPrimitive type, GXVtxFmt vtxfmt, u16 nverts)` | `void GXBegin(u32 primitive, u32 vtxfmt, u16 nverts)` | Same |
| `GXEnd` | `void GXEnd(void)` (extern; `GXVert.cpp:76` — patches `GX_AUTO` size, calls `fifo::finish_draw()`) | `void GXEnd(void)` (flushes pending vertices, draws) | Same signature, different mechanism |
| `GXSetProjection` | `void GXSetProjection(const void* mtx, GXProjectionType type)` | `void GXSetProjection(const void* mtx, u32 type)` | Same |
| `GXLoadPosMtxImm` / `GXLoadNrmMtxImm` | `void GXLoadPosMtxImm(const void* mtx, u32 id)` | identical | Same |
| `GXLoadTexMtxImm` | `void GXLoadTexMtxImm(const void* mtx, u32 id, GXTexMtxType type)` | `void GXLoadTexMtxImm(const void* mtx, u32 id, u32 type)` | Same |
| `GXSetViewport` | `void GXSetViewport(f32 left, f32 top, f32 wd, f32 ht, f32 nearz, f32 farz)` | identical | Same |
| `GXSetScissor` | `void GXSetScissor(u32 left, u32 top, u32 wd, u32 ht)` | identical | Same |
| `GXSetArray` | **`void GXSetArray(GXAttr attr, const void* data, u32 size, u8 stride, bool le)`** (`TARGET_PC`, `GXGeometry.h:36`) | `void GXSetArray(u32 attr, const void* data, u32 size, u8 stride)` | **CHANGED — extra `bool le` parameter.** The non-PC overload is the classic 3-arg `(attr, data, stride)`. No caller of `GXSetArray`/`GXSETARRAY` exists anywhere in Nookery `src/`/`pc/`/`include/` on master (only `libs/dolphin/src/gx/GXAttr.c:447`, the reference SDK, and `GXInit.c:252` calling the 3-arg form) — so the extra parameter is currently dead weight, but a restored renderer must pick one signature and the game must be compiled against the matching header |
| `GXCopyDisp` / `GXCopyTex` | `void GXCopyDisp(void* dest, GXBool clear)` / `void GXCopyTex(void* dest, GXBool clear)` | identical | Same |
| `GXSetCopyClear` | `void GXSetCopyClear(GXColor clear_clr, u32 clear_z)` | identical | Same |
| `GXBeginDisplayList` / `GXEndDisplayList` / `GXCallDisplayList` | `void GXBeginDisplayList(void* list, u32 size)` / `u32 GXEndDisplayList(void)` / `void GXCallDisplayList(const void* list, u32 nbytes)` | `GXCallDisplayList(void* list, u32 nbytes)` (non-const) | Same except constness |
| `GXLoadTexObj` | `void GXLoadTexObj(GXTexObj* obj, GXTexMapID id)` | `void GXLoadTexObj(void* obj, u32 id)` | Same (pointer width) |
| `GXInitTexObj` | `void GXInitTexObj(GXTexObj* obj, const void* data, u16 width, u16 height, GXTexFmt format, GXTexWrapMode wrapS, GXTexWrapMode wrapT, GXBool mipmap)` | `void GXInitTexObj(void* obj, void* image_ptr, u16 width, u16 height, u32 format, u32 wrap_s, u32 wrap_t, u8 mipmap)` | Same (pointer width; enum vs `u32`/`u8`) |
| `GXInitTexObjCI` | Same pattern + `u32 tlut` | Same pattern, `tlut_name` | Same |
| `GXSetTevOp` / `GXSetBlendMode` / `GXSetZMode` / `GXSetAlphaCompare` / `GXSetChanCtrl` / `GXSetFog` / `GXLoadLightObjImm` / `GXInitLightSpot` | Enum-typed params in Aurora, `u32` in legacy | — | Same ABI |
| `GXSetCopyFilter` | `void GXSetCopyFilter(GXBool aa, const u8 sample_pattern[12][2], GXBool vf, const u8 vfilter[7])` | `void GXSetCopyFilter(GXBool aa, const void* pattern, GXBool vf, const void* vfilter)` | Same (pointer width) |
| `GXGetTexObjData` | `void* GXGetTexObjData(const GXTexObj* tex_obj)` | `void* GXGetTexObjData(const void* obj)` | Same |
| `GXFlush` / `GXDrawDone` / `GXSetDrawSync` / `GXSetVtxDesc` / `GXSetVtxAttrFmt` / `GXSetTexCoordGen2` | Identical modulo enum-vs-`u32` | — | Same |

**Matrix input types (the one real semantic difference):** Aurora's
`GXLoadPosMtxImm` / `GXLoadNrmMtxImm` / `GXLoadTexMtxImm` / `GXSetProjection`
dereference the matrix argument as `const f32*` (12 floats, `GXTransform.cpp:58–67`).
Legacy's did the same (`memcpy(g_gx.pos_mtx[slot], mtx, sizeof(float)*12)`),
so the *renderer* side agrees — but the *producer* side changed: on master,
`emu64::N64Mtx_to_DOLMtx` converts N64 fixed-point matrices to `f32` before
calling these, and `Mtx_t` is `s32[4][4]` (see `audit-legacy-renderer.md`
§3.1). A restored renderer must keep reading `f32` matrices, **not** revert to
reading `long`/`Mtx` — the legacy `GXLoadPosMtxImm` already reads floats, so
this is a non-issue as long as nobody "fixes" it back to `long`.

## 3. Graphics ABI — the four questions

### 3.1 GBI command pointer handling

**Legacy (32-bit only, deleted on master):** bit-0 tagging.
`pc_gbi_pack_runtime_ptr` / `pc_gbi_unpack_runtime_ptr`
(`pc/src/pc_gbi_runtime.c`, deleted) + `_GBI_RUNTIME_PTR` /
`_GBI_STATIC_PTR` macros + an 8192-entry odd-pointer token table
(`include/PR/gbi.h:32–60` legacy) + `static_assert(sizeof(void*) ==
sizeof(unsigned int))`. A host pointer was smuggled through a `u32` GBI word
as `addr|1`, or via the token table at `0x02F00000 + slot*2`.
`emu64::seg2k0(u32)` unpacked it. **This cannot work on 64-bit and is gone.**

**Master / Aurora (the PR #48 pattern, still in force):** a sidecar.
`include/PR/gbi.h:1900` — `Gwords` gained a `uintptr_t address` field
(`offsetof(Gwords, address) == 8`, with static asserts that the low 32 bits
still overlay `w1`); `_GBI_STATIC_PTR(s)` expands to `0u, (uintptr_t)(s)`
(two words); `_GBI_SET_POINTER(cmd, ptr)` / `_GBI_GET_POINTER(cmd)` write/read
the sidecar (`gbi.h:40–48`); same pattern in `include/PR/abi.h:244–253`
(`Acmd.host.address`, `ACMD_SET_POINTER`). `emu64::seg2k0` now takes and
returns `uintptr_t`; `segments[]` entries are `uintptr_t`. The renderer itself
never sees GBI bytes — emu64 resolves segment addresses to host pointers and
emits immediate-mode `GX*` calls. **Consequence for the restore:** nothing to
do in the renderer for GBI pointers, *provided* the renderer never truncates a
pointer to `u32` itself (see §3.3 for the three places legacy did).

**How Aurora receives display lists (the other half of this question):**
Aurora does not receive GBI display lists at all. It receives a **GX FIFO
byte stream** (see §3.2). The only 64-bit pointers in that stream are the ones
Aurora's own GX functions deliberately write with `GX_WRITE_U64`:
`GX_AURORA_LOAD_ARRAYBASE` (u64 array address + u32 size + u8 LE flag),
`GX_AURORA_LOAD_TEXOBJ` (u64 texture data pointer), `GX_AURORA_LOAD_TLUT`
(u64 TLUT data pointer), `GX_AURORA_SET_TEX_IMG_PTR` (u64 image pointer),
`GX_AURORA_LOAD_COPY_DEST` (u64 copy destination, `GXFrameBuffer.cpp:241–244`),
and the readback capture commands (u64 stream/key/src). The command processor
reads them back with `reader.read<u64>()` and `reinterpret_cast<const
void*>` (`command_processor.cpp:596–735`). All other stream data is
big-endian-swapped `u8/u16/u32/f32` GX register writes. A legacy restore does
not need to parse this stream — but it must not *emit* it either (see §5:
excluding `aurora::gx` removes both the emitters and the consumer together).

### 3.2 Display-list consumption

Two different things, as in `audit-legacy-renderer.md` §2.2:

1. **N64 display lists (the real path):** parsed by emu64, translated to
   immediate-mode `GXBegin/GXPosition…/GXEnd`. Neither renderer sees N64 DL
   bytes. Unchanged by the restore.
2. **PC-side GX display lists:**
   - *Legacy:* `GXBeginDisplayList(void* list, u32 size)` recorded into a
     private byte buffer; `GXEndDisplayList()` returned the byte count;
     `GXCallDisplayList(void* list, u32 nbytes)` replayed a **private opcode
     stream of only four ops** (`PCGX_DL_OP_TEXCOPY_SRC/DST/COPY_FILTER/
     COPY_TEX`), decoded with `memcpy` of `u32` words and a `u64` destination
     for `COPY_TEX`. Used only for EFB→texture copies, not geometry.
   - *Aurora:* `GXBeginDisplayList` (`GXDispList.cpp`) redirects the FIFO
     writer into the caller-provided buffer (`fifo::begin_display_list(u8*,
     u32)`); `GXEndDisplayList` returns the byte count **rounded up to 32**
     (`fifo::end_display_list()`); `GXCallDisplayList(const void* data, u32
     nbytes)` flushes dirty state and pending primitives, then
     `fifo::write_data(data, nbytes); fifo::publish();` — i.e. the recorded
     bytes are re-injected into the live FIFO and processed by the command
     processor as if they had just been written. The stream is the full GX
     opcode set (CP/XF/BP + `GX_AURORA_*`), **not** a private 4-op subset.
     There is also an optimizer: `aurora::gx::dl::optimize(const u8* dl, u32
     size, desc, fmts)` (`lib/gx/dl.cpp:299`) merges triangle draws into
     `GX_AURORA_DRAW_INDEXED` (u8 opcode, u16 vertex count, u32 index count,
     u16 indices, packed vertex data); no caller was found outside `dl.cpp`
     in this scan, so it appears to be currently unused or called through
     the recording path — either way it is Aurora-internal.
   - *Seam consequence:* the two display-list formats are **incompatible**.
     A legacy restore must bring back the legacy 4-op private format (or
     extend it), and nothing recorded by Aurora can be replayed by it, or
     vice versa. In practice this only matters for the EFB→texture copy
     path (`GXCopyTex` inside a display list); geometry never goes through
     `GXCallDisplayList` in this game.

### 3.3 Texture addresses

| | Legacy | Aurora |
|---|---|---|
| Texture-object storage | Host-side `u32` array, 22 words (88 bytes); `[0]=IMAGE_PTR` = **host pointer truncated to `u32`** (`pc_gx_texture.c:205,226`); TLUT pointer likewise truncated (`:619,854,863`); EFB-capture key = truncated `u32` (`pc_gx.c:2104`) | Internal `GXTexObj_` struct (`lib/gfx/texture.hpp:67`): `const void* data` (full 64-bit pointer), `const void* userData`, `u32 texObjId` (monotonic), `u32 texDataVersion`, mode/image register shadows. Public `GXTexObj` is an opaque `u32 dummy[16]` (64 bytes) under `TARGET_PC` (`GXStruct.h`); `static_assert(sizeof(GXTexObj_) <= sizeof(GXTexObj))`. `GXTlutObj_` likewise holds `const void* data` + `tlutObjId`/`tlutDataVersion`; public `GXTlutObj` is `u32 dummy[10]` (40 bytes) |
| How the pointer reaches the GPU | Read out of the `u32` slot during `GXLoadTexObj`, CPU-decoded to RGBA8, `glTexImage2D` | `GXInitTexObj` stores the full pointer; `GXLoadTexObj` emits `GX_AURORA_LOAD_TEXOBJ` with `GX_WRITE_U64(reinterpret_cast<u64>(obj.data))` plus width/height/format/TLUT/id/version (`GXTexture.cpp`, `emit_loaded_texobj_metadata`); the render worker resolves it |
| Upload / decode | **CPU decode to RGBA8 for all GC formats** (`decode_gc_texture`: I4/I8/IA4/IA8/RGB565/RGB5A3/RGBA8/C4/C8/CMPR); no compressed upload, no mipmaps from game data | **Same for game textures:** `gfx::convert_texture` (`lib/gfx/texture_convert.cpp:575+`) CPU-decodes I4/I8/IA4/IA8/C4/C8/C14X2/RGB565/RGB5A3/RGBA8/CMPR (incl. `BuildRGBA8FromCMPR`, `BuildRGBA8FromGCN`) to RGBA8; palette textures via `convert_texture_palette` → `GX_TF_RGBA8_PC`. **Different for PC-native formats:** `*_PC` formats (`R8_PC`, `RG8_PC`, `RGBA8_PC`, `BC1_PC`) upload directly when `uses_direct_texture_upload()` (BC1 → `BC1RGBAUnorm` on supporting GPUs) — this is the texture-replacement path, not the game path |
| Cache key | `(truncated u32 image ptr, w, h, format, tlut_name, tlut_ptr_key, tlut_hash_key, content_hash)` | `(texObjId, texDataVersion, tlutObjId, tlutDataVersion)` for the object cache + content hash (`hash_texture_source`) for the content cache; pointer-identity replacement lookup via `find_pointer_replacement(obj)` |
| EFB capture | `GXCopyTex` stores the full-res GL texture keyed by truncated `u32` dest pointer; collisions possible | `GXCopyTex` emits `GX_AURORA_LOAD_COPY_DEST` with the **u64 dest as an opaque key** (not dereferenced — `AuroraReadbackCopySrc.src` is documented as "dest passed to GXCopyTex (unique identifier; not a real pointer)"); readback is async (`AuroraReadbackCaptureCopies` + `AuroraReadbackGet`) |

**Restore consequences:** (a) widen the three truncation sites to `uintptr_t`
(`TEXOBJ_IMAGE_PTR`, `TLUTOBJ_DATA`, EFB key) — the `u64 dest64` pattern
already used in legacy `GXCopyTex`/`GXCallDisplayList` is the template;
(b) the legacy 22-word texobj layout (88 bytes) **does not fit** Aurora's
64-byte public `GXTexObj` (`dummy[16]`) — the restore must either shrink the
layout to ≤16 words (drop the `GL_TEX` slot into a side table keyed by
`texObjId`, or store the GL handle outside the struct) or change
`GXStruct.h` to `dummy[22]` (a recompile-everything change; safe inside one
build, but it also changes every `GXTexObj` the game allocates);
(c) the `GXTlutObj` layout likewise differs (legacy 4 words / 16 bytes vs
Aurora 10 words / 40 bytes — legacy's 3-word use fits either way);
(d) keep CPU-decode-to-RGBA8 for game textures — Aurora proves the same
approach is still the right one; do not "fix" it into a compressed upload.

### 3.4 Memory layout

- **MEM1 (game RAM, 24 MB default + 256 MB in `aurora_main.cpp`'s
  `AuroraConfig.mem1Size`):** Aurora allocates it in
  `AuroraOSInitMemory()` (`lib/dolphin/os/OSMemory.cpp:28–34`):
  `MEM1Start = AllocMEM1(mem1Size)`, `MEM1End = MEM1Start + mem1Size`,
  `OSBaseAddress = (uintptr_t)MEM1Start`. **Platform split:**
  - *Windows x64, non-release only* (`_WIN64 && !NDEBUG`): reserves a full
    4 GiB with `VirtualAlloc` and places MEM1 at `memSpace + 0x80000000`,
    so GC logical addresses `0x80000000+` *are* host pointers (and a
    truncated 32-bit pointer still lands in guard pages). Guard regions for
    the whole GC memory map are also reserved (`GuardGCMemory()`).
  - *POSIX (macOS/Linux — the actual target):* `AllocMEM1` is just
    `calloc(1, size)`; `GuardGCMemory()` is an empty stub
    (`// TODO: posix impl`). **GC addresses are not host pointers on macOS.**
    Translation is explicit: `OSPhysicalToCached(u32 paddr)` returns
    `MEM1Start + paddr` (`OSAddress.cpp:15`), `OSCachedToPhysical(void*)`
    subtracts `MEM1Start`. Everything the renderer receives (vertex arrays,
    matrices, texture data, TLUTs) has already been translated to a host
    pointer by emu64/the game before the GX call — the renderer must
    dereference the pointer it is given and must never do `MEM1Start +
    gc_address` arithmetic itself, and must never assume a GC `u32` address
    fits in a host pointer.
- **MEM2 / ARAM (16 MB, `ARAM_DEFAULT_SIZE`, `AuroraConfig.mem2Size`):**
  Aurora `lib/dolphin/AR.cpp` — `sAramBuffer = calloc(1, mem2Size)` in
  `ARInit`; ARAM "addresses" are **offsets** into that buffer
  (`aramAddr → sAramBuffer + aramAddr`); `ARGetSize()` returns
  `g_config.mem2Size`; `ARGetStorageAddress()` returns the host base
  pointer. DMA is synchronous `memcpy` + immediate callback.
- **No `MEM_*` translation in the GX path on either side:** both renderers
  receive direct host pointers (`GXSetArray` base, `GXLoadTexObj` image
  pointer, `GXLoad* MtxImm` matrix pointer). The 64-bit safety of the whole
  design rests on the `uintptr_t` sidecar (§3.1) and on never truncating
  those pointers — which is exactly where legacy failed (§3.3).
- **EFB / XFB:** Aurora's EFB is a WebGPU render target; the XFB is a
  present target (`aurora::gfx::set_xfb_target`, presented automatically by
  `aurora_end_frame`). Legacy's EFB was a GL framebuffer + `GXCopyTex` /
  `GXCopyDisp` readbacks. The restore must map `VISetNextFrameBuffer` (a
  no-op in `aurora_vi.cpp`) to whatever the legacy present path needs — in
  legacy, `VIWaitForRetrace` did the swap; in 1.0 the swap belongs to
  Aurora's frame functions (see §5).

## 4. Duplicate-symbol risks (from `audit-platform-1.0.md`) — resolved

The platform audit flagged `ARGetBaseAddress`, `OSSetErrorHandler`,
`GBAGetProcessStatus`, `OSGetResetCode` as defined in both
`pc/src/aurora_platform.cpp` and `libs/dolphin/src/*`. Verified:

| Symbol | `pc/src/aurora_platform.cpp` | `libs/dolphin/src/*` | Aurora's own `lib/` | Linked in root build? |
|---|---|---|---|---|
| `ARGetBaseAddress` | `:662`, `u32 ARGetBaseAddress() { return 0; }` — **a stub returning 0** | `ar/ar.c:107`, `return 0x4000;` | **Not defined.** Aurora's `lib/dolphin/AR.cpp` has `ARGetSize()` and `ARGetStorageAddress()` (returns `void*` base) instead | Only the platform-file stub. `libs/dolphin/src` is **not compiled** by the root `CMakeLists.txt` (no `libs/dolphin` reference in `CMakeLists.txt`; it appears only in `configure.py` include paths / decomp matching) |
| `OSSetErrorHandler` | `:599`, real implementation (`__OSErrorTable`) | `os/OSError.c:41` | Not defined | Only the platform-file version |
| `GBAGetProcessStatus` | `:691`, `return -1;` (with `GBAInit`/`GBAGetStatus`/`GBARead`/`GBAWrite`/`GBAReset`/`GBAJoyBootAsync` stubs) | `gba/GBAGetProcessStatus.c:5` | Not defined | Only the platform-file stub |
| `OSGetResetCode` | `:614`, `return 0;` | `os/OSReset.c:233` | Not defined | Only the platform-file version |
| `GXAbortFrame` | `:649`, empty stub | (not in `libs/dolphin/src/gx` — different function) | Declared in `GXManage.h:25`, **defined nowhere in Aurora** | Only the platform-file stub; called from `JFWDisplay.cpp:534`, `shutdown.c:38` |
| `GXReadXfRasMetric` | `:651`, zeroes all four outputs | — | Declared in `GXPerf.h:10`, defined nowhere in Aurora | Only the platform-file stub |
| `GXSetCurrentGXThread` | `:646`, returns `OSGetCurrentThread()` | — | Declared in `GXFifo.h:19`, defined nowhere in Aurora | Only the platform-file definition; called from `emu64.c:672`, `shutdown.c:35` |
| `bcmp` | `:714`, `#ifdef _WIN32` only | — | — | Windows-only; not an issue on macOS |

**Verdict: no duplicate-symbol risk in the root build.** The "both" in the
platform audit is `aurora_platform.cpp` vs reference-only SDK sources that are
never compiled into `acgc`. The real finding is different and worth recording:

1. **`ARGetBaseAddress()` returning 0 is a live stub, not a duplicate.**
   Anything in the game that uses the ARAM base address gets 0 from the
   platform file; the real base is `ARGetStorageAddress()` in Aurora's AR
   implementation. A legacy restore that needs ARAM (it doesn't for
   rendering) should use `ARGetStorageAddress()`, not "fix" the stub.
2. **The GX-adjacent stubs in `aurora_platform.cpp` are load-bearing.**
   `GXAbortFrame`, `GXReadXfRasMetric`, `GXSetCurrentGXThread` are declared
   by Aurora's headers, called by the game, and defined *only* in Nookery's
   platform file. A restored legacy renderer **must not redefine them** —
   that would create the very duplicate the platform audit warned about.
   The same applies to `VIWaitForRetrace` et al. in `aurora_vi.cpp` (§1.6).
3. **`aurora::gd` is not linked by the root build** (root `CMakeLists.txt`
   links `aurora::card/core/dvd/gx/main/mtx/os/pad/si/vi` — no `gd`), so
   the `GD*` functions in `extern/aurora/include/dolphin/gd/` are
   declared but unavailable; the game doesn't call them. A legacy restore
   doesn't need GD either.

## 5. Seam design — the minimal interface for a restored legacy renderer

### 5.1 Build-time switch (non-negotiable)

One backend at a time, selected by a CMake option (e.g.
`NOOKERY_RENDERER={aurora,legacy-gl}`, default `aurora`):

```cmake
option(NOOKERY_RENDERER "Renderer backend" "aurora") # or "legacy-gl"
if(NOOKERY_RENDERER STREQUAL "legacy-gl")
  # add legacy pc_gx*.c + glad + shaders; DO NOT link aurora::gx
  # keep aurora::core/os/vi/pad/dvd/card/mtx/si/main
else()
  target_link_libraries(acgc PRIVATE aurora::gx)
endif()
```

What the switch excludes/includes:

| | Aurora build (today) | Legacy-GL build |
|---|---|---|
| Linked | `aurora::gx` (271 GX defs + `aurora::gx` engine) | **Not linked.** Legacy `pc_gx.c` + `pc_gx_tev.c` + `pc_gx_texture.c` + restored `glad` + `pc/shaders/*` |
| Kept in both | `aurora::core/os/vi/pad/dvd/card/mtx/si/main`, `pc/src/aurora_platform.cpp` (OS/AR/GX-thread stubs), `pc/src/aurora_vi.cpp`, `pc/src/aurora_main.cpp`, `pc/src/aurora_widescreen.cpp`, `pc_audio.c`, `pc_assets.c`, `pc_m_card.c` | Same |
| Deleted/kept out in legacy build | — | `pc/src/pc_vi.c`, `pc/src/pc_main.c` (entry stays in `aurora_main.cpp`), `pc_gbi_runtime.c` (sidecar scheme instead) |

Why it must be build-time, not runtime: every `GX*` name would otherwise be
defined twice (Aurora's 271 vs legacy's 200, 174 overlapping), and the two
implementations disagree about the *transport* (FIFO byte stream vs immediate
GL calls) — there is no common vtable to switch at runtime without rewriting
both sides. The switch is also what makes the `GXTexObj` size question (§3.3b)
decidable: with `aurora::gx` excluded, `GXStruct.h`'s `dummy[16]` can be
widened to `dummy[22]` for the legacy build only (guard with the same
`NOOKERY_RENDERER` option or a `TARGET_PC` sub-branch), or the legacy
renderer can keep its state out-of-struct.

### 5.2 Function list the restored renderer must implement

**Must implement (called by the game/emu64, or needed for correct rendering)
— 174 "in both" names, minus the ones that are provably no-ops on both sides:**

- Lifecycle/frame: `GXInit` (return `GXFifoObj*` to match the header; legacy
  returned `void*` — change it, `JUTGraphFifo.cpp:20` assigns the result),
  `GXFlush`, `GXDrawDone`, `GXSetDrawSync`, `GXReadDrawSync` (legacy had it;
  Aurora defines it as `return 0`), `GXSetDrawDone` — plus the legacy-only
  `pc_gx_init/shutdown/begin_frame` internals (not game-facing; `pc_gx_begin_frame`
  resets the `pc_emu64_frame_*` counters and `pc_gx_draw_call_count`).
- Vertex submission (all variants, immediate-mode): `GXBegin`, `GXEnd`,
  `GXPosition{1,2,3}{f32,u16,s16,u8,s8,1x16,1x8}`,
  `GXNormal{3f32,3s16,3s8,1x16,1x8}`, `GXColor{4u8,3u8,1u32,1u16,1x16,1x8,4f32}`,
  `GXTexCoord{1,2}{f32,u16,s16,u8,s8,1x16,1x8}`.
- Vertex format: `GXSetVtxDesc`, `GXSetVtxDescv`, `GXClearVtxDesc`,
  `GXSetVtxAttrFmt`, `GXGetVtxAttrFmt`, `GXSetArray` — **with the Aurora
  5-argument signature** (`attr, data, size, stride, bool le`) if the header
  keeps `TARGET_PC` (the game currently has no in-tree caller, but the header
  is the contract; the `le` flag tells the indexed fetch whether the array is
  little-endian — legacy ignored endianness because the whole process was
  32-bit LE by construction; on the restore, honour it or assert `le==false`
  for the game's big-endian arrays), `GXInvalidateVtxCache` (no-op).
- Transforms: `GXSetProjection`, `GXGetProjectionv`, `GXLoadPosMtxImm`,
  `GXLoadNrmMtxImm`, `GXLoadTexMtxImm`, `GXSetCurrentMtx`, `GXSetViewport`,
  `GXSetViewportJitter`, `GXSetScissor`, `GXSetScissorBoxOffset` (no-op),
  `GXSetClipMode` (no-op). Read matrices as **`f32`** (see §2.5).
- TEV: `GXSetNumTevStages`, `GXSetTevOp`, `GXSetTevColorIn/AlphaIn`,
  `GXSetTevColorOp/AlphaOp`, `GXSetTevOrder`, `GXSetTevColor`,
  `GXSetTevColorS10`, `GXSetTevKColor`, `GXSetTevKColorSel/AlphaSel`,
  `GXSetTevSwapMode/Table`, `GXSetTevIndirect`, `GXSetTevDirect`,
  `GXSetTevIndWarp`, `GXSetNumIndStages`, `GXSetIndTexMtx/Order/CoordScale`,
  `GXSetZTexture` (no-op). Plus the legacy `pc_gx_tev_*` shader-variant
  cache (regenerate `pc_shader_seed.h` if `PCGXShaderKey` changes).
- Lighting/channels: `GXSetNumChans`, `GXSetChanCtrl`, `GXSetChanAmbColor`,
  `GXSetChanMatColor`, `GXInitLight{Spot,DistAttn,Pos,Dir,Color,Attn,AttnA,AttnK}`,
  `GXLoadLightObjImm`, `GXGetLightPos/Color`, `GXInitFogAdjTable` (legacy-only,
  real function — restore it).
- Pixel/blend/depth: `GXSetAlphaCompare`, `GXSetBlendMode`, `GXSetZMode`,
  `GXSetColorUpdate`, `GXSetAlphaUpdate`, `GXSetCullMode`, `GXSetFog`,
  `GXSetFogRangeAdj`, `GXSetLineWidth`, `GXSetPointSize`,
  `GXEnableTexOffsets`, `GXSetTexCoordScaleManually`, plus the no-op set
  (`GXSetZCompLoc`, `GXSetDither`, `GXSetDstAlpha`, `GXSetFieldMask`,
  `GXSetFieldMode`, `GXSetPixelFmt`, `GXSetCoPlanar`, `GXSetTexCoordBias`).
- Copy/EFB: `GXSetCopyClear`, `GXCopyDisp`, `GXSetDispCopySrc/Dst`,
  `GXSetDispCopyYScale`, `GXGetYScaleFactor`, `GXSetCopyFilter`,
  `GXAdjustForOverscan`, `GXSetTexCopySrc/Dst`, `GXCopyTex`,
  `GXSetDispCopyGamma` (no-op), `GXSetCopyClamp` (no-op).
  `GXCopyTex`'s destination is a `void*` that is also a cache key — key it by
  the full `uintptr_t`, not a truncated `u32` (§3.3).
- Textures: `GXInitTexObj`, `GXInitTexObjCI`, `GXInitTexObjData`,
  `GXInitTexObjLOD`, `GXInitTexObjWrapMode`, `GXLoadTexObj`,
  `GXInvalidateTexAll`, `GXInitTlutObj`, `GXLoadTlut`, `GXGetTexObjData`,
  `GXGetTexObjFmt/Width/Height/WrapS/WrapT/MipMap`, `GXGetTexBufferSize`,
  `GXDestroyTexObj`, `GXDestroyTlutObj`, `GXInitTexCacheRegion` (no-op),
  `GXInvalidateTexRegion` (no-op), `GXInitTlutRegion` (legacy no-op — drop
  or keep as no-op). Widen all pointer slots to `uintptr_t` (§3.3).
- Display lists (legacy 4-op private format only): `GXBeginDisplayList`,
  `GXEndDisplayList`, `GXCallDisplayList`.
- FIFO (all no-ops / trivial stubs): `GXInitFifoBase`, `GXInitFifoPtrs`,
  `GXSetCPUFifo`, `GXSetGPFifo`, `GXSaveCPUFifo`, `GXGetCPUFifo`,
  `GXGetGPFifo`, `GXGetGPStatus`, `GXGetFifoPtrs`, `GXEnableBreakPt`,
  `GXDisableBreakPt`, plus `GXInitFifoLimits`, `GXGetFifoBase/Size/Status/Limits`,
  `GXGetOverflowCount`, `GXResetOverflowCount`, `GXSaveGPFifo`,
  `GXRedirect/Restore/ResetWriteGatherPipe`, `GXSetBreakPtCallback`,
  `GXSetVerifyLevel/Callback`, `GXSetDrawSyncCallback`, `GXSetTexRegionCallback`,
  `GXWaitDrawDone`, `IsWriteGatherBufferEmpty` — restore as no-ops returning
  the legacy values (0/NULL/1 as appropriate) or omit if the header permits.
  Do **not** implement a write-gather pipe.
- Misc: `GXSetMisc` (no-op), `GXDrawSphere` (no-op), `GXSetNumTexGens`,
  `GXSetTexCoordGen2`, `GXGetNumXfbLines`, `GXPixModeSync`, `GXTexModeSync`
  (no-ops).

**Must NOT implement (already provided elsewhere — redefining = duplicate
symbol):** `GXAbortFrame`, `GXReadXfRasMetric`, `GXSetCurrentGXThread`
(`aurora_platform.cpp`); `VIWaitForRetrace`, `VIGetRetraceCount`,
`VIGetNextField`, `VIGetDTVStatus`, `VISetBlack`, `VISetNextFrameBuffer`,
`VIGetCurrent/NextFrameBuffer`, `VISetPre/PostRetraceCallback`
(`aurora_vi.cpp`); `VIInit`, `VIConfigure`, `VIConfigurePan`, `VIGetTvFormat`,
`VIFlush` (`aurora::vi`); `ARGetBaseAddress`, `OSSetErrorHandler`,
`GBAGetProcessStatus`, `OSGetResetCode` (`aurora_platform.cpp`).

**Need not implement (Aurora-only, no game callers):** the 97 Aurora-only
functions in §2.4 (SDK getters, `GX_AURORA_*` extensions, `__GX*`
internals), the `GXPoke*/GXPeek*` family, `GXDrawCube*`/`GXDrawTorus` etc.
Exception: `GXSetViewportRender`, `GXSetScissorRender`,
`GXSetProjectionFull`, `AuroraSetViewportPolicy` are called from `pc/`
(`aurora_widescreen.cpp`, `aurora_mouse_cursor.cpp`, `aurora_main.cpp`) —
the legacy build needs equivalents for those call sites (map them onto the
legacy `pc_widescreen_*` helpers and the renderer's own viewport/scissor
state) or stub them behind the same build switch.

### 5.3 Who owns what (ownership table)

| Concern | Owner in the legacy-GL build | Notes |
|---|---|---|
| Window + GL context | **Aurora** (SDL3 window via `aurora_get_window()`; renderer creates a GL 3.3 core context on that window with `SDL_GL_CreateContext`, or `NSOpenGL` on macOS) | Do **not** create a second window; do not revive `pc_main.c`. Context creation is the one piece `pc_main.c` did that has no 1.0 equivalent — it belongs in the renderer init, using Aurora's window |
| Event pump | **Aurora** (`aurora_update()` in `ac_aurora_begin_frame`) | Renderer does no event handling |
| Frame pacing + present | **Aurora** (`aurora_begin_frame()` / `aurora_end_frame()` + `apply_frame_limit()` in `aurora_main.cpp`); `VIWaitForRetrace` stays in `aurora_vi.cpp` (counters + callbacks only) | The legacy renderer's present call must be hooked into `ac_aurora_end_frame` (or `aurora_end_frame` must be taught to call the renderer's swap). Legacy `pc_vi.c`'s spin-wait pacing and `SDL_GL_SwapWindow` must **not** come back — the swap is a present of Aurora's surface in the Aurora build, and in the legacy build it is a GL buffer swap on Aurora's window, driven from the same place |
| Vsync | **Aurora** (`aurora_enable_vsync`) | Map to `SDL_GL_SetSwapInterval` on the renderer's context |
| GX state + draw dispatch | **Legacy renderer** (`pc_gx*.c`) | Immediate-mode; no FIFO stream |
| TEV → shaders | **Legacy renderer** (`pc_gx_tev.c` + `default.vert/frag` + regenerated `pc_shader_seed.h`) | GLSL 330 core; macOS supports up to 4.1 core, so 3.3 is fine |
| Texture decode + cache | **Legacy renderer** (`pc_gx_texture.c`) | CPU decode to RGBA8 (as Aurora does); widen pointer slots; fit texobj state in 64 bytes or widen `GXStruct.h` (§3.3b) |
| Texture packs | `acgc_texture_replacements.cpp` (Aurora-texture based) | The legacy `pc_texture_pack.c` hook must be re-pointed at `acgc/texture_replacements.hpp` or dropped; BC7 needs `GL_ARB_texture_compression_bptc`, absent on macOS — entries are skipped, as before |
| Widescreen / aspect | `aurora_widescreen.cpp` + `pc_widescreen_*` (already 1.0) | Renderer calls these instead of owning aspect (`pc_gx_update_aspect` logic moves out of the renderer) |
| Input / audio / saves / DVD / OS threads | Unchanged 1.0 layers | Renderer-independent; audio is SDL3-direct, input is Aurora events + `acgc` |
| `pc_gx_draw_call_count` diagnostic | Legacy renderer increments it in `pc_gx_begin_frame`/draw dispatch | Only surviving `pc_gx*` symbol on master; keep the declaration in `pc_platform.h` |
| `GXSetCopyClear` clear colour | Called from `aurora_main.cpp:472` (`GXSetCopyClear({bg…}, 0xFFFFFF)`) | Must exist in the legacy renderer (it does — same signature) |

### 5.4 What must be a build-time switch (checklist)

1. `NOOKERY_RENDERER` CMake option; `aurora::gx` linked **only** in the
   Aurora build; legacy `pc_gx*.c` + `glad` + shaders compiled **only** in
   the legacy build.
2. `GXStruct.h` `GXTexObj` size (`dummy[16]` vs legacy `dummy[22]`) — either
   guard it on the renderer option or shrink the legacy layout to ≤16 words.
3. `GXSetArray` signature — pick the 5-arg `TARGET_PC` form in the shared
   header and implement it in the legacy renderer (ignoring `le` is only
   safe if the game's arrays are big-endian; assert otherwise).
4. `GXInit` return type — change legacy to return `GXFifoObj*`.
5. `pc_platform.h` — the 32-bit `#error` gate is already gone on master; do
   not bring it back. `u32 = unsigned long` is still LP64-unsafe (see
   `audit-legacy-renderer.md` §3.1) — audit every `u32` holding a pointer or
   a 32-bit game value at the ABI boundaries and use `uint32_t`/`uintptr_t`
   explicitly.
6. Deleted dependencies — stub or remove `pc_profiler_*` calls,
   re-point the texture-pack hook, verify each `g_pc_settings` field the
   renderer reads against the new `acgc/settings.hpp` system.
7. `GX_AURORA_*` call sites in `pc/` — map or stub behind the switch
   (`AuroraSetViewportPolicy`, `GXSetViewport/ScissorRender`,
   `GXSetProjectionFull`).
8. Present hook — `ac_aurora_end_frame` must swap the legacy GL buffers
   instead of (or in addition to) presenting Aurora's surface; frame pacing
   stays in `aurora_main.cpp`.

### 5.5 Open verifications (not done here — no build was attempted)

- Whether `GXInitFifoBase`'s `base`/`size` arguments (from `JUTGraphFifo`)
  are honoured or ignored by the legacy `GXInit` (legacy ignored them; the
  FIFO is fake on both sides, so this is safe, but confirm no caller reads
  the `GXFifoObj` fields).
- Whether any JSystem code path calls the Aurora-only getters
  (`GXGetTexObj*`, `GXGetVtxDesc*`) — a grep for callers returned none for
  the undefined set, but the defined Aurora-only getters were not all
  caller-checked; a missing one would be a link error in the legacy build,
  which is self-revealing at link time.
- The `dl::optimize` caller (none found outside `dl.cpp`) — if it is dead
  code, the display-list optimizer is not a behavioural dependency.
- `GXSetDrawSyncCallback` / `GXSetTexRegionCallback` returning the previous
  callback vs NULL — legacy returned NULL; match that.
