# Audit: PR #48 — "Full 64-bit migration" (birabittoh)

- **PR:** [flyngmt/Nookery#48](https://github.com/flyngmt/Nookery/pull/48) — open, unmerged
- **Author:** birabittoh (fork `birabittoh/ACGC-PC-Port`, branch `master`)
- **Head:** `915fb86b` (fetched locally as branch `pr48-head`; fork is still alive)
- **Base:** `7b4e0513` (Version 0.9.1.1)
- **Size:** **288 files, +5128 / −1409**, 33 commits
- **Current master audited against:** `1295ed19` ("Fix DT on villager fishing bobbers")
- **PR body claims:** tested on Linux i686/x86_64, Windows i686/x86_64, macOS ARM64/x86_64 (as of commit `be97585`); fixed: macOS custom textures, 64-bit gyroid-audio crash; open: line artifacts closing billboard keyboard/UI.
- **Audit date:** 2026-12-01. Read-only; no source files modified, nothing built.

## Method

The PR diff (`git diff 7b4e0513...pr48-head`) was classified file-by-file into exactly one bucket:

- **(A) Required for 64-bit execution** — pointer truncation, `u32` vs pointer, `uintptr_t`/`intptr_t`, struct packing/alignment, `size_t`, ARAM/DVD address handling, audio pointer fixes (incl. the gyroid crash).
- **(B) Graphics-specific** — GX/GBI, `gbi.h`/`abi.h` graphics parts, `pc_gx*`, `pc_gbi_ptr.h`, texture handling, display lists, vertex/matrix handling that is only about rendering.
- **(C) Other** — build system, platform/CI, docs, NES emu, unrelated refactors, pure cleanups.

Boundary calls: `include/PR/abi.h` audio-command (`Acmd`) pointer work is (A) — audio runs on 64-bit regardless of renderer — while `include/PR/gbi.h` display-list (`Gfx`) pointer work is (B). `emu64.c` is (A) overall (its core is the 16-byte `Gfx` problem) with (B) rendering-behaviour riders noted separately.

For every major (A) change, current master was spot-checked with `git grep`/`git show master:<path>` to decide whether the equivalent fix is **ALREADY IN MASTER** (verbatim or in equivalent form), **PARTIAL**, or **MISSING**.

### Counting caveat

Bucket **line** totals reconcile exactly with the PR (+5128/−1409). File counts per chunk sum to 295 vs 288 unique because the `src/static` chunk's report listed 84 files against 77 verified in its pathspec; treat file counts as approximate and line counts as exact.

## Headline totals

| Bucket | Files (approx.) | + lines | − lines |
|---|---|---|---|
| (A) Required for 64-bit execution | ~231 | +3420 | −992 |
| (B) Graphics-specific | ~15 | +1232 | −239 |
| (C) Other | ~49 | +476 | −178 |
| **Total** | **288** | **+5128** | **−1409** |

| Chunk | Files | + / − | (A) / (B) / (C) by lines |
|---|---|---|---|
| `include/` | 55 | +872 / −225 | A 701/116, B 118/91, C 53/18 |
| `pc/` + CI/README | 36 | +1880 / −266 | A 472/64, B 1071/120, C 337/82 |
| `src/static`, `src/system`, `src/data`, `src/bg_item`, top-level `src/*.c` | 77 | +2020 / −587 | A 1991/583, B 0, C 29/4 |
| `src/actor`, `src/furniture`, `src/game`, `src/effect` | 120 | +356 / −331 | A 256/229, B 43/28, C 57/74 |

## The most important context: master took a different 64-bit design

PR #48 cannot be cherry-picked onto current master, for two reasons:

1. **Master diverged massively from the PR base.** The old OpenGL PC layer the PR patches is gone: `pc/src/pc_aram.c`, `pc_dvd.c`, `pc_gx.c`, `pc_gx_texture.c`, `pc_mtx.c`, `pc_os.c`, `pc_main.c`, `pc_vi.c`, `pc_texture_pack.c`, `pc_stubs*.c`, `pc/include/pc_gx_internal.h`, `pc/CMakeLists.txt` do not exist in master. Master is the "Nookery" Aurora rework (Vulkan/D3D12/D3D11/Metal renderers). `include/dolphin/*` moved to `libs/dolphin/include/dolphin/*`.
2. **Master already did much of the same work, differently.** Instead of PR #48's raw `uintptr_t` widening and widened-`w1` unions, master uses named typedefs (`JaudioObjectId`, `mPlayer_label_t`, `JKRAramAddress`, `NaLoadAddress`, `Jac_DVDAddress` — all `= uintptr_t`) and a **sidecar** pattern: `Gwords` keeps `u32 w1` plus a `uintptr_t address` field (`_GBI_SET_POINTER`/`_GBI_GET_POINTER`), and `Acmd` has a `host.address` sidecar with an `ACMD_SET_POINTER` macro. Applying PR #48 verbatim would conflict with those designs.

Net assessment: **~60% of PR #48's (A) intent is already in master in equivalent form. The genuinely missing (A) work is structural, not the mechanical casts** — see §5.

---

## 1. Bucket (A) — Required for 64-bit execution

### 1.1 The foundational type fix — MISSING (most important gap)

PR #48 fixes the root cause: on LP64 (Linux/macOS 64-bit), C `long` is 8 bytes, so the codebase's `u32`/`s32` were 64-bit wide.

| File | PR change | Master status |
|---|---|---|
| `include/types.h` | `s32`: `signed long` → `int32_t`; `u32`: `unsigned long` → `uint32_t`; adds `s32_compat`/`u32_compat` (`long`-width, for fields that must stay GC-sized); `s64`/`u64`/`f64` get `ATTRIBUTE_ALIGN(8)` | **MISSING** — verified: master still has `typedef signed long s32;` (L43), `typedef unsigned long u32;` (L47); no `s32_compat`/`u32_compat`/`ATTRIBUTE_ALIGN` in `include/` |
| `include/PR/ultratypes.h` | `TARGET_PC`: `u32`/`s32`/`u64`/`s64` via `stdint.h` instead of `long` | **MISSING** — master `TARGET_PC` branch just `#include <dolphin/types.h>`, still `long`-based |
| `include/dolphin/types.h` | Same `long` → `int32_t`/`uint32_t`; `#ifndef` guards on `INT_MIN`/`INT_MAX` | **MISSING** — now `libs/dolphin/include/dolphin/types.h`; still `signed long s32`, `unsigned long u32` |
| `pc/include/pc_types.h` | `unsigned long u32` → `uint32_t` etc. from `<stdint.h>`; adds `ATTRIBUTE_ALIGN` | **MISSING** — master still `typedef unsigned long u32`, and `libs/dolphin/include/dolphin/types.h:18` even has `typedef u32 uintptr_t; // Manually added` |

This is the single most load-bearing missing change: with `u32` still 64-bit on LP64, every struct field and ABI slot typed `u32` is the wrong width.

### 1.2 Truncated-pointer recovery — MISSING (no equivalent)

Two new headers introduce a recovery mechanism for pointers already truncated to 32 bits by GBI/audio command words:

| File | PR change | Master status |
|---|---|---|
| `pc/include/pc_gbi_ptr.h` (**new**, +64) | `pc_gbi_recover_ptr(unsigned int truncated)` reconstructs a full 64-bit pointer from a truncated GBI `w1`: checks arena range (`arena_memory` + 48 MB, wrap-aware), then `pc_image_base` high bits; `GBI_PTR_TRUNC(p)` macro for storing. Used by `emu64_utility.c::seg2k0()` | **MISSING** — verified: `git grep "recover_ptr\|pc_gbi_ptr" master` is empty. Master instead has a `uintptr_t emu64::seg2k0(uintptr_t)` overload that passes any address `> UINT32_MAX` through unchanged — i.e. it relies on pointers never being truncated in the first place |
| `pc/include/pc_audio_ptr.h` (**new**, +40) | `pc_audio_ptr_base` + `pc_audio_ptr_init()` captures upper 32 bits of any audio-heap pointer; `pc_audio_recover_ptr(unsigned int)` ORs them back. Comment: "Audio Acmd commands pack pointers into u32 w1 fields, truncating on 64-bit." 32-bit branch is a no-op | **MISSING** (no such file) — but **dead code in the PR itself**: `pc_audio_recover_ptr`/`pc_audio_ptr_init` have zero callers in `pr48-head`; only `pc_audio.c` includes the header and defines `pc_audio_ptr_base` |

### 1.3 Audio pointer fixes (incl. the gyroid crash) — mostly already in master, structural part missing

| File / area | PR change | Master status |
|---|---|---|
| `include/PR/abi.h` | `Acmd` union gains `struct { unsigned int w0; unsigned int w1; void* ptr; } pc`; all pointer macros (`aADPCMdec`, `aPoleFilter`, `aEnvMixer`, `aLoadBuffer`, `aPan`, `aResample`, `aSaveBuffer`, `aSetLoop`, …) write `_a->pc.ptr = (void*)(uintptr_t)(s)`; non-PC branch gets `(unsigned int)(uintptr_t)(s)` casts | **ALREADY (equivalent)** — master `Acmd` has a `host` sidecar `{Awords words; uintptr_t address}` + `ACMD_SET_POINTER`, used 11× |
| `include/jaudio_NES/audiocommon.h` | `TARGET_PC` variants of `aLoadCache`, `aLoadBuffer2`, `aSaveBuffer2`, `aPCM8dec`, `aFirFilter` write `_a->pc.ptr`; new `Nap_SetPtr` | **ALREADY (equivalent)** — master uses `ACMD_SET_POINTER`; filter macro uses `Nap_SetPointer(…, (uintptr_t)(pFilter))` |
| `src/static/jaudio_NES/internal/system.c` (+626/−47) | **Parallel 64-bit reimplementation of bank/wavetable relocation**: new GC-layout structs (`smzwavetable_gc`, `wtstr_gc`, `perctable_gc`, `voicetable_gc`, `percvoicetable_gc`) mirroring GC binary layout with `u32` in place of pointer fields; byte-swap helpers `pc_swap_*_gc`; new `__WaveTouch_PC()` (mallocs a native `smzwavetable`, relocates sample/loop/book pointers, visited-map `pc_wt_visited[512]`, `is_relocated` bit-24 check); new `Nas_BankOfsToAddr_Inner_PC()` (allocates native tables, relocates wavetables/envelopes); parallel reloc tables `pc_alloc_relocs`/`pc_get_entry_addr`/`pc_set_entry_addr` with `AG.seq_relocs/bank_relocs/wave_relocs` (`uintptr_t` arrays) because `ArcEntry.addr` is a `u32`; plus mechanical `u32`→`uintptr_t` widening of `Nas_StartDma`, `Nas_WaveDmaCallBack`, `__Load_Wave`, `Nas_SetExtPointer`, `OFS2RAM`/`BANK_ENTRY` macros | **PARTIAL** — master already has `pc_swap_*`, in-place `Nas_BankOfsToAddr_Inner`, `__Load_Wave`/`Nas_FastCopy` taking/returning `uintptr_t` (38 `uintptr_t` hits). **MISSING**: all `_PC` functions, `*_gc` structs, `pc_alloc/get/set_entry_addr`, `seq/bank/wave_relocs`; `Nas_StartDma` still `u32 device_addr` (master:251), `__WaveTouch` still `u32 ram_addr` (master:266), `Nas_WaveDmaCallBack` still `u32` (master:329), `Nas_SetExtPointer` still `s32 data` (master:759). This is the biggest missing (A) item and the one most likely tied to the gyroid-audio crash |
| `pc/src/pc_audio.c` | `AIInitDMA(u32 addr, u32 size)` → `AIInitDMA(uintptr_t addr, u32 size)`, dropping the `(s16*)(uintptr_t)addr` truncating cast; includes `pc_audio_ptr.h`, defines `pc_audio_ptr_base` | **ALREADY IN MASTER** — verified: `master:pc/src/pc_audio.c:83` |
| `pc/src/pc_nes_fixnes.c` | `extern AIInitDMA(uint32_t, uint32_t)` → `(uintptr_t, uint32_t)`; call site drops `(uint32_t)(uintptr_t)fixnes_audio_buf` truncation | **ALREADY IN MASTER** — `master:pc/src/pc_nes_fixnes.c:81,228` |
| `include/dolphin/ai.h` | `AIInitDMA(u32 start_addr, …)` → `uintptr_t` | **MISSING** — `libs/dolphin/include/dolphin/ai.h:20` still `AIInitDMA(u32 start_addr, u32 length)` |
| `include/jaudio_NES/audiostruct.h` | `Bgload_`/`lpscache_::current_device_addr`, `WaveLoad::device_addr` `u32`→`uintptr_t`; `macro::stack[4]`→`stack[8]` (64-bit overflow smashed `depth`); `AudioGlobals` gains `seq/bank/wave_relocs` parallel arrays | **PARTIAL** — `Bgload_`/`lpscache_` use `NaLoadAddress` (=`uintptr_t`); macro stack fixed differently (`AUDIO_MACRO_STACK_DEPTH` 16 on PC). **MISSING**: `WaveLoad::device_addr` still `u32` (L710); no `seq/bank/wave_relocs` arrays |
| `include/jaudio_NES/system.h` | `Na_SyncProc` return `s32`→`void*`; `Nas_WaveDmaCallBack` `device_addr` `u32`→`uintptr_t`; `Nas_SetExtPointer` param `s32`→`uintptr_t` | **PARTIAL** — master `Na_SyncProc` returns `uintptr_t`, `Nas_FastCopy` takes `uintptr_t SrcAddr`; but `Nas_WaveDmaCallBack` still `u32 device_addr`, `Nas_SetExtPointer` still `s32 param` |
| `include/jaudio_NES/cmdstack.h`, `dspproc.h`, `heapctrl.h` | `JPorthead_::_00/_04`, `Add_Portcmd*`/`Get_Portcmd` `u32*`→`uintptr_t*`; `DsetupTable`/`DsyncFrame`/`DiplSec`/`DagbSec` address args `u32`→`uintptr_t`; `Jac_InitMotherHeap(jaheap_*, u32, …)`→`uintptr_t` base | **MISSING** — master still `u32*` / `u32` in all three |
| `src/static/jaudio_NES/internal/*` (25 files: `aictrl`, `aramcall`, `audiothread`, `bankread`, `channel`, `cmdstack`, `connect`, `driver`, `driverinterface`, `dspboot`, `dspbuf`, `dspinterface`, `dspproc`, `dummyrom`, `dvdthread`, `heapctrl`, `ipldec`, `jammain_2`, `memory`, `neosthread`, `oneshot`, `rspsim`, `seqsetup`, `sub_sys`, `track`, `waveread`) | Mechanical `u32`→`uintptr_t` widening across audio DMA/ARAM/DSP/RSP paths | **Mixed** — ALREADY (same or named-type equivalent): `aictrl.c`, `driverinterface.c`, `oneshot.c`, `ipldec.c`, `jammain_2.c`, `seqsetup.c`, `memory.c`, `neosthread.c`, `dummyrom.c`/`dvdthread.c` (via `Jac_DVDAddress` = `uintptr_t`), `connect.c`, `sub_sys.c` (`Nap_SetPointer` + `asVoidPtr`), `driver.c` callback fixes, `rspsim.c` partially (`void*` signatures instead of PR's `Acmd*`). MISSING: `bankread.c`/`waveread.c` (`PTconvert` still `u32 base_address`), `cmdstack.c` (`Add_Portcmd` still `u32*`), `dspproc.c`, `dspbuf.c`/`dspinterface.c` (0 `uintptr_t` on master), `heapctrl.c` (`Jac_InitMotherHeap` still `u32 startAddr`), `audiothread.c` (still `switch ((int)msg)`), `channel.c` (`OS_BASE_CACHED` pointer checks still present), `track.c` (0 `uintptr_t`), `emusound.c` (`HS_Event_Update` still old version) |
| `include/audio.h`, `include/jaudio_NES/game64.h`, `melody.h`, `rhythm.h` | Audio object IDs `u32`→`uintptr_t` in `sAdo_OngenPos`, `sAdo_RhythmStart/Stop`, `Na_OngenPos`, `Na_RhythmPos`, `Na_FurnitureInst`, `na_melody_id_hist`, etc. | **ALREADY (equivalent)** — master uses `JaudioObjectId` (=`uintptr_t`, `include/jaudio_NES/identity.h:7`) in all of them |
| `src/static/jaudio_NES/internal/audioconst.c` | `AGC` heap sizes doubled on 64-bit (0x70000/0x38000/0x28000 → 0xE0000/0x70000/0x50000) | **MISSING** — master still 0x70000/0x38000/0x28000 |
| `src/static/jaudio_NES/game/game64.c_inc` | `audiomemory` 0x90000→0x120000 on 64-bit; `SHIIN2BOIN[a]` bounds check; `Na_SysLevStart` `sou_sys_lev[i]._1++` out-of-bounds fix; `Na_OngenPos` loop-bound fix | **PARTIAL** — IDs already `JaudioObjectId`; **MISSING**: `audiomemory` still 0x90000, `SHIIN2BOIN[a]` unguarded, `Na_SysLevStart` bug still present with its `//! BUG` comment |
| `src/static/jaudio_NES/internal/rspsim.c` | `RspStart2(u32*)`/`RspStart(u32*)` → `RspStart2(Acmd*)`/`RspStart(Acmd*)`, `CMD_PTR` macro (`cmd->pc.ptr` on PC), `cmd->words.w1` reads (Acmd is 16 B on 64-bit) | **PARTIAL** — master uses `void*` signatures; PR's `Acmd*`/`CMD_PTR` form missing |

### 1.4 ARAM / DVD / heap address plumbing — mostly still 32-bit on master

| File / area | PR change | Master status |
|---|---|---|
| `include/JSystem/JKernel/JKRAram.h` | ARAM addresses `u32`→`uintptr_t`: `JKRAramBlock::mAddress`, `getAddress()`, `JKRAramHeap::mHead/TailAddress`, `mAudio/Graph/UserMemoryPtr`, `JKRAMCommand::mSource/mDestination`, `mainRamToAram`/`aramToMainRam`/`JKRAramPcs` params; `long`→`s32` in ctors/`create` | **PARTIAL** — `JKRAMCommand::mSource/mDestination` are `JKRAramAddress` (=`uintptr_t`), `prepareCommand`/`orderAsync`/`orderSync` use it. But `JKRAramBlock::mAddress` still `u32`, `getAddress()` returns `u32`, `mHead/TailAddress`, `mAudio/Graph/UserMemoryPtr`, `mainRamToAram`/`aramToMainRam` all still `u32` |
| `include/JSystem/JKernel/JKRArchive.h` | `SDIFileEntry::mData` (`void*`, 8 bytes) replaced on PC by `u32 mData_pad` to preserve 0x14-byte RARC layout + parallel `mFileEntryDataPtrs` array with `get/setFileEntryData()`; `getAramAddress*`/`fetchResource_subroutine` `u32`→`uintptr_t`; `JKRCompArchive::_60`→`uintptr_t` | **PARTIAL** — `JKRArchiveDataAddress` (=`uintptr_t`) exists and is used for `_60` and one param. But `mData` is still `void*`, no pad/parallel array, `getAramAddress*` still `u32` |
| `JKRAramArchive` / `JKRCompArchive` / `JKRDvdArchive` / `JKRMemArchive.cpp` (+ `JKRArchivePri`/`JKRArchivePub.cpp`) | Parallel `mFileEntryDataPtrs` (`void**`, `calloc`'d) + `get/setFileEntryData()` because `SDIFileEntry::mData` is a `u32` on GC; `getAramAddress*`/`fetchResource_subroutine` `u32`→`uintptr_t`; `open(long)`→`open(s32)` | **MISSING** — `git grep mFileEntryDataPtrs master` is empty; `getAramAddress` still `u32`; JKRAramArchive/JKRMemArchive/JKRDvdArchive have 0 `uintptr_t` on master |
| `JKRAramBlock` / `JKRAramHeap` / `JKRAramPiece.cpp` | Block/heap base addresses and `JKRAMCommand` src/dst `u32`→`uintptr_t`; `doneDMA(uintptr_t)` | **MISSING** — 0 `uintptr_t` hits on master in all three files |
| `src/static/JSystem/JKernel/JKRAram.cpp` | `mainRamToAram`/`aramToMainRam`/`JKRDecompressFromAramToMainRam`/`JKRAramPcs` args `u32`→`uintptr_t`; `checkOkAddress` alignment logic fixed | **PARTIAL** — master has `uintptr_t` only at call sites; `mainRamToAram`/`aramToMainRam` still `u32 address` (master:110,185) |
| `include/JSystem/JKernel/JKRDecomp.h`, `JKRDvdAramRipper.h` | `DecompCallback(u32)`→`(uintptr_t)`; `JKRDecompressFromDVDToAram`/`FromAramToMainRam`, `loadToAram*` address params `u32`→`uintptr_t` | **PARTIAL** — callbacks use `JKRAramCallbackArg` (=`uintptr_t`); the address params still `u32` |
| `include/dolphin/ar.h` (+ `pc/src/pc_aram.c`) | `ARQRequest::source/dest` `u32`→`uintptr_t`, `ARQCallback(u32)`→`(uintptr_t)`, `ARStartDMA`/`ARQPostRequest` addresses →`uintptr_t`, `ARAlloc` returns `uintptr_t` | **MISSING** — `libs/dolphin/include/dolphin/ar.h` still `u32 source/dest`, `ARQCallback(u32)`, `ARStartDMA(u32,…)`, `ARAlloc` returns `u32`. (`pc_aram.c` itself deleted in master; master's `libs/dolphin/src/ar/ar.c` still uses `u32` signatures, acceptable there because ARAM addresses are 16 MB offsets, not host pointers) |
| `include/dolphin/os/OSUtil.h` | `OSRoundUp/Down32B` cast `(u32)(x)`→`(uintptr_t)(x)` | **MISSING** — master still `(((u32)(x) + 0x1F) & ~(0x1F))` |
| `src/static/dolphin/ar/ar.c`, `arq.c` | `ALIGN_NEXT((u32)…)`→`(uintptr_t)`; `ARQPostRequest` src/dst `u32`→`uintptr_t` on `TARGET_PC` | **MISSING** — no `uintptr_t` hits on master in either file |
| `src/static/JSystem/JKernel/JKRHeap.cpp`, `JKRExpHeap.cpp`, `JKRThread.cpp`, `JKRAramStream.cpp`, `JKRDvdAramRipper.cpp`, `JKRDvdRipper.cpp`, `JKRDecomp.cpp` | `uintptr_t` for ARAM/stream/DVD addresses, heap block arithmetic, `dispose_subroutine(uintptr_t, uintptr_t)`, `JKRDecomp::decodeSZS` `*(u32*)`→`JKRDECOMP_READU32BE` (endianness), JKRHeap operator `new`/`delete` malloc-fallback w/ arena check (`pc_is_arena_ptr`) | **PARTIAL** — master has `uintptr_t` in JKRExpHeap (13), JKRHeap (5), JKRThread (2), JKRAramStream (3), JKRDvdAramRipper (2), JKRDvdRipper (2). Master JKRHeap operator new is a **different redesign** (`size_t` + `JKRHeapToken`); PR's malloc-fallback/`pc_is_arena_ptr` version is missing; `decodeSZS` still uses `*(u32*)` on master |
| `include/JSystem/JKernel/JKRHeap.h` | `dispose_subroutine(u32,u32)`→`(uintptr_t,uintptr_t)` | **ALREADY** — master `dispose_subroutine(uintptr_t begin, uintptr_t end)` |
| `include/JSystem/JKernel/JKRFileLoader.h` | `getResSize` return `long`→`s32` on `TARGET_PC` (LP64 `long` is 64-bit) | **ALREADY** — master has `virtual s32 getResSize(const void*) const = 0` unconditionally |
| `pc/src/pc_dvd.c` | Replaces hardcoded GC 32-bit `DVDFileInfo` offsets (`0x18` FILE*, `0x30` startAddr, `0x34` length, `memset 0x3C`) with `offsetof()` on locally mirrored `DVDCommandBlock_PC`/`DVDFileInfo_PC` structs with real `void*` fields | **MISSING — file deleted in master, superseded.** DVD now via `libs/dolphin/src/dvd/` + `JKRDvdFile.cpp`; the hardcoded-offset problem no longer exists in that form |
| `pc/src/pc_os.c` | `static u8* arena_memory` → exported non-static (so `pc_gbi_ptr.h` recovery can read it); `OSInit` arena alloc rewritten: 64-bit uses plain `mmap`/`VirtualAlloc` (OS picks high address); 32-bit keeps fixed-address loop `0x10000000–0x50000000` with `MAP_FIXED_NOREPLACE`; `OSCashedToPhysical`/`OSUncachedToPhysical` add explicit `(uintptr_t)` casts | **MISSING — file deleted in master, superseded.** No `arena_memory` anywhere in master; master tracks a `malloc_arena_size` atomic in `pc/src/aurora_platform.cpp` instead |
| `pc/include/pc_platform.h` | Removes `#error "This project must be compiled as 32-bit (pointer size != 4 bytes)"`; `pc_image_base/end`: `unsigned int`→`uintptr_t`; `PC_MAIN_MEMORY_SIZE` 24 MB → 48 MB on 64-bit ("structs with pointer fields are larger"); adds Apple includes, `<setjmp.h>`; crash-protection API (`pc_crash_protection_init`, `pc_crash_set_jmpbuf`, `pc_crash_get_addr/data_addr`); `_Static_assert`s on `u32`/`uintptr_t` sizes | **PARTIAL** — the 32-bit `#error` is gone from master, but `pc_image_base/end` are **still `unsigned int`** (verified: `pc_platform.h:101-102`, `aurora_main.cpp:84`), `PC_MAIN_MEMORY_SIZE` still 24 MB, crash-protection API absent |
| `pc/src/pc_main.c` (+208/−20) | `pc_image_base/end` `unsigned int`→`uintptr_t`; ELF parsing split into `Elf64_Ehdr/Phdr` vs `Elf32_` branches; macOS branch using `dladdr()`; **crash protection**: Win32 VEH (`pc_veh_handler`, `AddVectoredExceptionHandler`, `longjmp`) + POSIX `sigaction` handler for SIGSEGV/SIGILL/SIGFPE — the safety net for unrecoverable truncated pointers (PR's `seg2k0` comment: "Unrecoverable — return as-is (may crash, handled by VEH/signal)") | **MISSING — file deleted in master; key fix absent from its successor.** Entry point is now `pc/src/aurora_main.cpp`, which still declares `unsigned int pc_image_base = 0`; no VEH/signal crash protection in master |
| `src/system/sys_ucode.c` | `long long`/`unsigned long long` fifo arrays → `s64`/`u64` | **ALREADY** — master:3,5 |
| `src/TwoHeadArena.c` | `THA_alloc16`/`THA_allocAlign`/`THA_getFreeBytesAlign` masks `(u32)`→`(uintptr_t)` | **ALREADY** — master:63-77 (slightly different spelling, `(s64)mask`) |
| `src/famicom_emu.c` | `my_alloc_init` alignment arithmetic `(u32)`→`(uintptr_t)` | **ALREADY** — master:29-30 (`uintptr_t aligned`; `tsize` is `size_t` on master — equivalent) |
| `src/static/Famicom/famicom.cpp` | `SetupExternCommentImage`: `u32 size` → `size_t size` | **ALREADY** — master shows `size_t size;` |
| `src/static/libc64/__osMalloc.c` | `OS_MALLOC_DATA2BLOCK`/`NEXTMEMBLOCK`, `__osMallocAddBlock`, `__osMallocAlign_NoLock`, `__osMallocR`, `__osRealloc` pointer arithmetic `(u32)`→`(uintptr_t)` | **ALREADY** — master has all of these as `uintptr_t` |
| `src/static/jsyswrap.cpp` | `SystemHeapSize` `(u32)arena`→`(uintptr_t)arena` diff with 0x200 (vs 0xD0) reserve, comment "overhead is larger on 64-bit"; plus a disabled (`if (0 && …)`) ARAM debug log | **PARTIAL** — master computes it differently (`32MB` or `static_cast<u32>(arena_hi − arena_lo)`); PR's `−0x200` form and debug log missing |
| `src/static/initial_menu.c` | `initial_menu_cleanup`: `int msg` → `OSMessage msg` (message is a pointer) | **MISSING** — no `OSMessage msg` on master |
| `include/JSystem/JUtility/JUTException.h` | `waitTime(long)`→`s32`; `queryMapAddress*` `long` param→`s32` | **MISSING** — master still `waitTime(long)`, `queryMapAddress(..., long, ...)` |
| `include/JSystem/JUtility/JUTVideo.h` | `pre/postRetraceProc(unsigned long)`→`u32` on PC | **ALREADY** — master has `preRetraceProc(u32)` / `postRetraceProc(u32)` |
| `include/graph.h` | `GRAPH_ALLOC`: `(int)tail_p - (int)(size)` → `(intptr_t)tail_p - (intptr_t)(size)` | **ALREADY (equivalent)** — master rewrote the macro with plain pointer arithmetic, no `int` cast at all |
| `include/jaudio_NES/ipldec.h`, `rspsim.h`, `sub_sys.h`, `dummyrom.h` | `DSPTask::cmd` `u32`→`uintptr_t`; `RspStart/RspStart2(u32* pTaskCmds)`→`Acmd*`; adds `Nap_SetPtr(u32, void*)`; `ARAMStartDMAmesg` `dramAddr` `u32`→`uintptr_t` | **ALREADY (equivalent)** — master: `uintptr_t cmd`, `void* pTaskCmds`, `Nap_SetPointer(u32, uintptr_t)`, `Jac_DVDAddress dramAddr` |
| `include/m_player.h`, `include/m_player_lib.h` | ~17 `label` fields / `item_net_catch_label*` / `able_force_speak_label` / `snowball_label` + related function-pointer params `u32`→`uintptr_t` | **ALREADY (equivalent)** — master uses `mPlayer_label_t` (=`uintptr_t`) for all of them |
| `include/m_scene.h` | `mSc_DATA_PLAYER/CTRL_ACTORS/ACTORS/OBJ_BANK/DOOR_DATA` macros cast pointers via `(u32)` → properly-typed union members on PC | **ALREADY (equivalent)** — master macros use `mSc_SCENE_PTR(p)` = `((uintptr_t)(p))`; `param3` is `uintptr_t` |
| `pc/src/pc_stubs.c` | `bcmp(const void*, const void*, unsigned int n)` → `size_t n`, matching the libc prototype (required to build on 64-bit) | **ALREADY IN MASTER** (in successor file) — `pc/src/aurora_platform.cpp:714` |

### 1.5 Game code: the ~100-file mechanical sweep — already in master

The bulk of `src/actor`, `src/furniture`, `src/game`, `src/effect` (108 files, +256/−229) is one uniform idiom, driven by the two header changes above (`sAdo_OngenPos`/`Na_OngenPos` IDs and `mPlayer_label_t`):

- `sAdo_OngenPos((u32)actorx, …)` → `(uintptr_t)actorx` (same for `sAdo_Rhythm*`, `sAdo_RoomIncectPos`), in every insect actor, furniture actor, effect, and player file.
- Net-catch `label`/`catch_label`/`pl_label`/`stung_label`/`notice_label`/`able_force_speak_label` vars `u32`→`uintptr_t`.
- `ALIGN_NEXT((u32)ptr, N)` → `ALIGN_NEXT((uintptr_t)ptr, N)` for heap/object-exchange arithmetic (`m_field_make.c`, `m_scene.c`, `m_submenu.c`, `m_submenu_ovl.c`, `m_catalog_ovl.c`, `m_player_lib.c`, `ac_npc_ctrl.c_inc`).

**Master status: ALREADY IN MASTER, in evolved form.** Spot-check of 21 sampled files found zero old `(u32)` pointer casts remaining; master uses `JaudioObjectId`/`mPlayer_label_t` typedefs, and `STRUCTURE_ACTOR.arg1/arg3` were widened `int`→`intptr_t`.

Genuine gaps inside this sweep (all (A)):

| File | PR change | Master status |
|---|---|---|
| `src/game/m_card.c` | `bg_info->data = (void*)((uintptr_t)data + ofs)` (×2); `IS_ALIGNED((uintptr_t)buf, 32)` | **MISSING — the only clean miss in the whole sweep.** Verified: master lines 628, 669, 828 still have the exact old `(u32)` forms |
| `ac_train0.c`, `ac_train0_move.c_inc` | Engineer `ACTOR*` stored in `train0->arg3` via `(int)` cast → replaced with boolean flag + `Actor_info_fgName_search(…, SP_NPC_ENGINEER, …)` lookup | PR form missing; hazard fixed differently — master `arg3` is now `intptr_t` |
| `ac_house.c` | `#ifdef TARGET_PC`: `aHUS_GET_ANIMAL_P` → `Save_GetPointer(animals[arg2])`, `SET_ANIMAL_P` → no-op | PR form missing; fixed differently — master `arg1` is `intptr_t`, uses `(Animal_c*)(uintptr_t)arg1` / `Save_GetPointer` at call sites |
| `ac_ins_goki.c` | `#ifdef TARGET_PC`: `aIGK_GET_ITEM_P` → `mFI_GetUnitFG(…)` lookup, `SET_ITEM_P` → no-op; timer macros `f32_work0/1` → `s32_work1/2` | PR form missing; fixed differently — master adds a real pointer field `pc_item_p`; timer remap not adopted |
| `ac_npc_ctrl.c_inc` | NPC slot buffer `0x9D0`→`0xC00` on `TARGET_PC` ("64-bit: NPC structs are larger due to pointer widening"), size guard `0xA40`→`0xC00` | PR form missing; fixed better in master — `aNPC_ACTOR_CLASS_SLOT_SIZE` = `sizeof(NPC_ACTOR) + 0x100` on `TARGET_PC`, with compile-time assert and runtime guard |
| `ac_ins_kera.c` | 6 lines of casts + 1 outlier: `aINS_dt_angle_step(game, 0x300)` → literal `0x300` | Casts in master; the `dt_angle_step` removal is missing (master line 341 still calls it) |

### 1.6 emu64 display-list interpreter — partially in master

| File | PR change | Master status |
|---|---|---|
| `src/static/libforest/emu64/emu64_utility.c` (+133/−17) | Rewrites `emu64::seg2k0` (was `u32`, with `static_assert(sizeof(void*)==sizeof(u32))` and `pc_gbi_unpack_runtime_ptr` bit-0 tagging) to `uintptr_t emu64::seg2k0(uintptr_t)`: 64-bit path passes full pointers (`>0xFFFFFFFF`) through, image-range check, N64 segment resolution (0x03–0x0F), otherwise truncated-pointer recovery via `pc_gbi_recover_ptr()`; 32-bit path adds `seg2k0_is_committed()` using `VirtualQuery` (Windows) / `mincore` (Linux) with a 32-entry page cache, plus a >512 KB-offset heuristic | **PARTIAL** — master `seg2k0` already `uintptr_t` (simple: `>UINT32_MAX` passthrough + segment resolve; verified). **MISSING**: `pc_gbi_recover_ptr`, `seg2k0_page_cache`/`seg2k0_is_committed` |
| `src/static/libforest/emu64/emu64.c` (+313/−126) | Core (A): `Gfx` is 16 bytes on 64-bit (`words.w1` is `uintptr_t` at offset 8, while union member structs expect their second `u32` at offset 4). New macros `GFX_W1_U32` and `GFX_COMPACT`/`GFX_COMPACT_SELF` (+ `EMU64_GFX_COMPACT_PTR`) build a packed 8-byte `{w0,w1}` buffer to cast to `Gsettile`/`Gloadtile`/`Gloadblock`/`Gsettilesize`/`Gloadtlut`/`Gsetimg2`/`Gscissor`/`Gfillrect`/`Gvtx`/`Gtri1`/`Gtri2`/`Gquad`/`Gculldl`/`Gtexture_internal`/`Gmoveword`/`Gmovemem`/`Gspecial1`/`Gmtx`/`Gsetothermode_dolphin` etc. All `dl_G_*` handlers read pointers via `this->gfx_p->words.w1` + `seg2k0()`; new `this->resolved_imgaddr` (`uintptr_t`) in `dl_G_SETTIMG`; `DL_stack` and `gfx_p` arithmetic `(u32)`→`(uintptr_t)`; `texture_cache_alloc` alignment via `uintptr_t`; combine handlers rebuild the `u64` combine value from `w0 \| (w1<<32)`; `dl_G_MTX` perspective detection rewritten to use converted float `mtx44[2][3]` because `Mtx_t` uses `long` (8 bytes) | **PARTIAL** — master solved the same `w1` problem differently via `_GBI_GET_POINTER` and already has `uintptr_t` DL stack, `gfx_p` arithmetic, `texture_cache_alloc`, `dram`/`addr` in LOADTILE/LOADBLOCK/LOADTLUT. **MISSING**: `GFX_W1_U32`, `GFX_COMPACT`/`EMU64_GFX_COMPACT_PTR`, `resolved_imgaddr`, `pc_gbi_recover_ptr`, and the `mtx44[2][3]` perspective detection (master still uses `(u16)(*mtx)[1][3]==0`) |
| `src/static/libforest/emu64/emu64_print.cpp` | `segchk(u32)`→`segchk(uintptr_t)`, `(u32)` casts in `snprintf` | **ALREADY** — master:57 `segchk(uintptr_t segment_addr)` |
| `src/data/model/{ctl_sentaku,ctl_win1,kan_waku,kan_win}.c` | `gsSPDisplayList(anime_N_txt + 0x18/0x30/0x48/0x58/0x70)` → `+ N * sizeof(Gfx)` (Gfx is 16 B on 64-bit, 8 B on GC; hardcoded byte offsets were wrong) | **MISSING** — no `sizeof(Gfx)` in `src/data/model/` on master |

---

## 2. Bucket (B) — Graphics-specific

### 2.1 GBI / display lists

| File | PR change | Master status |
|---|---|---|
| `include/PR/gbi.h` (+141/−~) | `Gwords.w1`: `unsigned int`→`uintptr_t` on 64-bit PC (so `Gfx` becomes 16 bytes); `_GBI_STATIC_PTR`→`(uintptr_t)(s)`, `_GBI_SET_W1`/`_GBI_SET_W1_RAW` replace `_GBI_RUNTIME_PTR`/truncating `(unsigned int)` casts in `gsDma*`, `gsSPVertex`, `gsDPSet*`, `gsSPBranchLessZ`, `gsSPLoadUcode*`, `gDPSetColorImage`, etc.; `Mtx_t` `long`→`s32_compat`, `TexRect`/`Gsetcolor::color` `unsigned long`→`u32_compat`; `Mtx`/`Vp`/`Light`/`Ambient`/`Hilite`/`Gfx` gain `ATTRIBUTE_ALIGN(8)`; `GBI_FIXUP_PTR` becomes no-op (old 32-bit pack/unpack runtime-pointer helpers removed) | **PARTIAL** — master uses the sidecar design instead: `Gwords` keeps `u32 w1` + `uintptr_t address` field, `_GBI_SET_POINTER`/`_GBI_GET_POINTER`, `_GBI_STATIC_PTR(s)` → `0u, (uintptr_t)(s)`; `Gsetcolor` overlay guarded by `static_assert`s. PR's widened-`w1`, `_GBI_SET_W1(_RAW)`, `s32_compat`/`u32_compat` (`Mtx_t` still `long`), and `ATTRIBUTE_ALIGN(8)` are all absent — needs reconciliation, not blind application |
| `include/PR/gs2dex.h` | `uObjBg`, `uObjSprite`, `uObjMtx`, `uObjSubMtx`, `uObjTxtr` gain `ATTRIBUTE_ALIGN(8)` | **MISSING** — 0 `ATTRIBUTE_ALIGN` occurrences on master |
| `include/libforest/emu64/emu64.hpp` | Display-list interpreter: `segchk`/`seg2k0` and `segments[]`/`DL_stack[]` `u32`→`uintptr_t`, `rdpHalf_1` `u32`→`uintptr_t`, new `gfx_c` compact `{u32 w0; u32 w1}` union + `EMU64_GFX_COMPACT_PTR` (because 16-byte `Gfx` breaks 8-byte union views) and `resolved_imgaddr` (`uintptr_t`) | **PARTIAL** — `segchk`/`seg2k0`/`segments`/`DL_stack`/`rdpHalf_1` already `uintptr_t` on master; `gfx_c`/`EMU64_GFX_COMPACT_PTR`/`resolved_imgaddr` absent |
| `include/libforest/gbi_extensions.h` | Removes 32-bit `pc_gbi_pack/unpack_runtime_ptr` helpers; `_GBI_STATIC_PTR`→`(uintptr_t)(s)` on 64-bit; `gsDPParam*`/`gsDPLoadTLUT_Dolphin`/`gsDPSetTextureImage_Dolphin` use `_GBI_SET_W1(_RAW)` | **PARTIAL** — master has the sidecar `_GBI_STATIC_PTR(s)` → `0u, (uintptr_t)(s)` and `uintptr_t imgaddr`/`tlut_addr`; no `_GBI_SET_W1` anywhere on master |

### 2.2 PC renderer (all superseded by Aurora — files deleted in master)

| File | PR change | Master status |
|---|---|---|
| `pc/src/pc_gx.c` (+4/−4) | EFB capture table: `u32 dest_ptr`→`uintptr_t dest_ptr`; `pc_gx_efb_capture_store/find(u32)`→`(uintptr_t)`; call site drops `(u32)(uintptr_t)dest` truncation (GXCopyTex full-res capture) | N/A — file deleted; no `efb_capture` anywhere in master; GL renderer replaced by Aurora |
| `pc/src/pc_gx_texture.c` (+138/−100) | Replaces the `u32[22]` array + `TEXOBJ_*` index macros (which stored `image_ptr` via `(u32)(uintptr_t)` truncation) with proper `PCTexObj`/`PCTlutObj` structs holding `void* image_ptr`/`data`; texture cache `data_ptr`/`tlut_ptr` `u32`→`uintptr_t`; all `GXGetTexObj*` accessors rewritten to struct fields; `GXLoadTlut` adds native-vs-BE detection via `pc_image_base <= addr < pc_image_end`; adds a disabled-by-default `[TEX]` diagnostic block | N/A — file deleted; no `PCTexObj`/`TexCacheEntry`/`TEXOBJ_IMAGE_PTR` in master; texture handling now in Aurora |
| `pc/include/pc_gx_internal.h` | EFB capture declarations `u32`→`uintptr_t` | N/A — file deleted |
| `pc/src/pc_mtx.c` (+12/−12) | Matrix layout: `typedef long long int Mtx_t[4][2]` → `typedef s32 Mtx_t[4][4]`; `FTOFIX32(x)` `(long)`→`(s32)` (LP64 `long` is 8 bytes — the 64-bit correctness fix); `guMtxF2L` `int`/`int*`→`s32`/`s32*`, plus sign-extension fix `((u32)e2 >> 16)`; `Mtx` union gains `ATTRIBUTE_ALIGN(8)` | N/A in this form — file deleted; **but the underlying bug is still present in the decomp lib**: master `include/libultra/gu.h:18` still has `#define FTOFIX32(x) (long)((x) * (float)0x00010000)`, and `src/static/libultra/gu/mtxutil.c:15-16` still uses it |
| `pc/src/pc_bc7.cpp` / `pc/src/pc_bc7.h` (**new**, +13/+11) | Thin C wrapper: `pc_bc7_decomp_block(block_bytes, rgba_4x4)` calls `bc7decomp::unpack_bc7()` and expands 16 `color_rgba` pixels to RGBA bytes | MISSING — no equivalent in master |
| `pc/lib/bc7decomp.cpp` / `pc/lib/bc7decomp.h` (**new**, +679/+179) | Vendored third-party BC7 block decoder (`namespace bc7decomp`, `unpack_bc7`, `color_rgba`); used only by `pc_bc7.cpp` | MISSING — no equivalent in master (master's only "bc7" hits are asset-name substrings like `0xBC7080`) |
| `pc/src/pc_texture_pack.c` (+33/−2) | BC7 DDS textures: previously rejected outright on `!g_has_bc7`; now, when the GL driver lacks BC7 (macOS), decodes blocks to RGBA via `pc_bc7_decomp_block()` and uploads with `glTexImage2D` instead of `glCompressedTexImage2D`; adds a GL-error `fprintf` on upload failure | N/A — file deleted; no `g_has_bc7`/`pc_bc7` in master; texture-pack system replaced (`acgc_texture_replacements.cpp`) |

### 2.3 Rendering-behaviour riders (not pointer fixes)

| File | PR change | Master status |
|---|---|---|
| `src/actor/m_actor.c` | `Actor_draw_actor_no_culling_check2`: `#ifdef TARGET_PC` returns `TRUE` unconditionally (disables software frustum culling — "PC/OpenGL projection produces values in a different range"); also deletes the `PC_ENHANCEMENTS` widescreen `x_edge` correction | **MISSING** — master instead keeps culling and recalibrates `x_edge` from the aspect ratio under `#ifdef TARGET_PC` (different fix) |
| `src/actor/m_font_main.c_inc` | Font glyph rendering: `vtx->v.cn[3] = 0` → `255`; poly mode gated to `mFont_MODE_FONT` only (rect mode otherwise); `u32 ulx/uly/lrx/lry` → `int …_i` with offscreen clamp ("negative coordinates would wrap when stored in unsigned GBI bitfields") | **MISSING** — master line 361 still `cn[3] = 0`, line 518 still unconditional `flag = mFont_SENTENCE_FLAG_USE_POLY` |
| `src/static/libforest/emu64/emu64.c` (riders) | `draw_rectangle` saves/restores projection matrix (fixes mFont text after rect draws); `dirty_check` calls `pc_gx_flush_if_begin_complete()` before state changes; `G_SHADE`-off now uses `GX_SRC_REG` instead of pulling black vertex colors; `dl_G_SETCOMBINE` skips `replace_combine_to_tev` on PC (TEV bitfield layout is endian-dependent, garbled on LE); `dl_G_TRIN` gains a `setup_1tri_2tri_1quad(first_vtx)` call | **MISSING** on master (all five) |

---

## 3. Bucket (C) — Other

| File / group | PR change | Master status |
|---|---|---|
| `pc/CMakeLists.txt` (+39/−16) | Removes the `CMAKE_SIZEOF_VOID_P EQUAL 8` → `FATAL_ERROR "MUST be built as 32-bit"` gate; adds `pc_bc7.cpp` + `lib/bc7decomp.cpp` to sources; Apple `GL_SILENCE_DEPRECATION` + OpenGL/Cocoa/IOKit linking; Clang 64-bit build rejected with `FATAL_ERROR` ("64-bit builds require GCC"); removes `-Dnullptr=NULL` hack; extra decomp warning suppressions | N/A — file deleted. Effect already in master via new build system (root `CMakeLists.txt` + `CMakePresets.json`; no 32-bit enforcement) |
| `pc/cmake/Toolchain-linux32.cmake` (+35/−4) | 32-bit Linux toolchain rework: multilib `gcc`/`g++` instead of `i686-linux-gnu-` cross compilers; `-m32 -msse2 -mfpmath=sse` (fixes animation "twitching"/camera bugs from x87 excess precision); 32-bit library search paths; SDL2 multiarch header workaround | N/A — file absent from master; 32-bit Linux builds are not in master's CI |
| `pc/cmake/FixSDL2-i686.cmake` (**new**, +23) | Points `SDL2::SDL2` at the 32-bit runtime lib for multilib i686 builds | N/A — file absent from master |
| `.github/workflows/build.yaml` (**new**, +124) | New CI: 6 jobs — Windows-x86_64 + Windows-i686 (MSYS2 MINGW64/32), Linux-x86_64 + Linux-i686 (multilib + `Toolchain-linux32.cmake`), macOS-ARM64 + macOS-x86_64 (Rosetta 2 + x86_64 Homebrew). Uploads `pc/build/bin/` (or `build32/`) artifacts | Superseded / already exceeded in master. Master `.github/workflows/build.yml` builds Linux x86_64 **and aarch64**, macOS arm64 + x86_64, iOS arm64, Android arm64-v8a, Windows x64 + arm64 (MSVC, CMake presets). It does **not** build i686/32-bit at all |
| `README.md` (+89/−18) | Rewrites build instructions from MSYS2-32-bit-only to per-platform (Windows 32-bit + **64-bit**, macOS Apple Silicon & Intel, Linux x86_64/ARM64); notes GCC required on 64-bit, Clang 32-bit-only | Superseded — master README rewritten for Nookery (native 64-bit on all platforms via Aurora) |
| `.gitignore` (+1) | Adds `build64/` | Superseded — master `.gitignore:22` has `/build*/` |
| `pc/lib/fixnes/{apu,audio_fds,audio_mmc5,audio_n163,audio_s5b,audio_vrc6,audio_vrc7}.c` (7× +1/−1) | Mechanical, identical in all 7: `#include <malloc.h>` → `#include <stdlib.h>` (portability; `<malloc.h>` doesn't exist on macOS) | **ALREADY IN MASTER** (verified for `apu.c`) |
| `pc/src/pc_settings.c` (+1/−8) | Removes `g_pc_frame_limit_override` consumption from `apply_frame_limit_setting()` (folded into the `g_pc_no_framelimit` rename) | Not carried over — master still uses `g_pc_frame_limit_override` |
| `pc/src/pc_stubs_cpp.cpp` (+1/−1) | C++ cast fix: `seekPos(amount, SEEK_CUR)` → `seekPos(amount, (JSUStreamSeekFrom)SEEK_CUR)` | N/A — file deleted; equivalent not verified |
| `pc/src/pc_vi.c` (+17/−28) | Frame-pacing refactor, not 64-bit: replaces `g_pc_nes_active`/`g_frame_limiter`-based pacing with fixed 16,667 µs target (8,333 µs when `g_pc_fast_forward`, 2x), gated by `g_pc_no_framelimit`; FPS title gains `[2x]` suffix | N/A — file deleted; successor is `pc/src/aurora_vi.cpp` (not diffed for equivalence) |
| `include/dolphin/card/` (10 files, +2 each) | `#ifndef TARGET_PC` guards around the `long`-typed overloads (`long CARDCheck(long)`, `long CARDCreate(…)`, etc.) so only the `s32` versions exist on PC | **MISSING** — `long` decls still present in `libs/dolphin/include/dolphin/card/*` on master. LP64-overload hygiene, not runtime pointer correctness — borderline (A)/(C) |
| `include/_mem.h` | On PC, include system `<string.h>` instead of the console declarations | **ALREADY** — master has the same `#ifdef TARGET_PC` + `#include <string.h>` |
| `include/libc/string.h` | Include-guard rename `_STRING_H_` → `_LIBC_STRING_H_` | Superseded — master uses `ACGC_LIBC_STRING_H` guard + `#error` on `TARGET_PC` |
| `include/libc64/math64.h` | `f32 fsqrt(f32)` → `game_fsqrt` + `#define fsqrt game_fsqrt` (name-collision avoidance) | **ALREADY (equivalent)** — master has `#define fsqrt libc64_fsqrt` |
| `include/libultra/libultra.h` | On macOS/Linux, include `<strings.h>` and don't redeclare `bcmp`/`bcopy`/`bzero` | **PARTIAL** — master includes `<strings.h>` and declares `bcmp(const void*, const void*, size_t)` |
| `include/libultra/osContPad.h` | `errno` macro permanently `#undef`'d so the `OSContPad::errno` field works | **MISSING** — no `errno` mention in master `osContPad.h` at all |
| `include/MSL_C/ctype.h` | Guard rename `_CTYPE_H` → `_MSL_C_CTYPE_H`; `#include <ctype.h>` → `#include_next <ctype.h>` | **MISSING** — master still `_MSL_CTYPE_H` guard and plain `#include <ctype.h>` |
| `include/sys_ucode.h` | `long long int` → `s64`, `unsigned long long` → `u64` for ucode arrays/getters (cosmetic on LP64) | **ALREADY** — master already `s64`/`u64` |
| `include/JSystem/JUtility/JUTFont.h` | Adds `#include <string.h>` on `TARGET_PC` | **MISSING** — no such include on master |
| `src/static/jaudio_NES/internal/ja_calc.c` | Include path case fix `msl` → `Msl` | **ALREADY** — master:3 |
| `src/static/JSystem/JFramework/JFWDisplay.cpp` | Adds `#include <string.h>` under `TARGET_PC` | **ALREADY** — master:2 (unconditional) |
| `src/static/libc64/math64.c` | Rename `fsqrt` → `game_fsqrt` (name collision) | **MISSING** — no `game_fsqrt` on master |
| `src/game.c` | `#undef errno` (SDL2 macro vs `pad_t.errno`); wraps `this->exec(this)` in `setjmp`/`pc_crash_set_jmpbuf` crash recovery printing doing_point/addr | **MISSING** — neither on master |
| `src/graph.c` | Rename `g_pc_speedhack_enabled` → `g_pc_fast_forward`; adds `pc_emu64_frame_dl_cmds/crashes` diag externs | **MISSING** — master still uses `g_pc_speedhack_enabled` (master:128,446) |
| `src/actor/ac_animal_logo.c` | PC title-menu cleanup: removes `g_pc_title_main_menu_visible = 1;` set; adds `(ANIMAL_LOGO_ACTION_PROC)` cast on `aAL_pc_game_start_wait` | N/A — neither symbol exists anywhere in master; the PC title-menu path is absent/restructured there |
| `src/actor/ac_arrange_room.c` | `Arrange_Room_Actor_move()` (K&R, no args) → `(ACTOR*, GAME*)` — function-pointer signature conformance | **ALREADY IN MASTER** (line 175) |
| `src/actor/ac_kamakura_indoor.c`, `ac_nog_nabe.c`, `ac_sugi_barbecue.c`, `ef_otikomi.c`, `ac_my_house_move.c_inc`, `ac_ins_kera.c` (outlier lines), `m_train_control.c` (`fflush(stdout);`) | Behaviour rewrites / timing refactors / debug leftovers bundled with the (A) casts in the same files (see §1.5 and the actor-chunk report) | Casts already in master; the behaviour rewrites are **MISSING** and none is 64-bit-required — porting them is a judgment call, not a migration need. The `fflush(stdout)` should not be ported |
| `src/actor/ac_birth_control.c`, `ac_intro_demo.c`, `src/game/m_event.c` | Whitespace-only (blank-line removals, re-indentation; `git diff -w` is empty) | Not material |

---

## 4. New files introduced by the PR

| File | Bucket | Notes |
|---|---|---|
| `pc/include/pc_gbi_ptr.h` | (A) | Truncated GBI-pointer recovery; actively used by `emu64_utility.c::seg2k0()` in the PR. **No equivalent in master** |
| `pc/include/pc_audio_ptr.h` | (A) | Audio-pointer recovery; **dead code in the PR itself** (zero callers) |
| `pc/src/pc_bc7.cpp`, `pc/src/pc_bc7.h` | (B) | Thin wrapper over the vendored BC7 decoder. No equivalent in master |
| `pc/lib/bc7decomp.cpp`, `pc/lib/bc7decomp.h` | (B) | Vendored BC7 decoder (+858 lines). No equivalent in master |
| `pc/cmake/FixSDL2-i686.cmake` | (C) | 32-bit SDL2 fix. Absent from master |
| `.github/workflows/build.yaml` | (C) | 6-platform CI. Master uses a different, broader `build.yml` |

---

## 5. Verdict — which (A) changes are still missing from master

### Already in master (do NOT re-apply)

- The whole ~100-file mechanical `u32`→`uintptr_t` sweep in actors/furniture/effects/player code — done more thoroughly via `JaudioObjectId` / `mPlayer_label_t` typedefs and `intptr_t` struct fields.
- `Acmd` pointer handling via the `host.address` sidecar + `ACMD_SET_POINTER`; `Gfx` pointer handling via the `Gwords.address` sidecar.
- The two live audio-pointer fixes: `AIInitDMA(uintptr_t)` in `pc_audio.c` and `pc_nes_fixnes.c`; `bcmp(..., size_t)`.
- `JKRHeap::dispose_subroutine(uintptr_t, uintptr_t)`, `JKRFileLoader::getResSize` returning `s32`, `JUTVideo` `u32` procs, `ipldec.h`/`rspsim.h`/`sys_ucode.h`, `graph.h`'s cast-free `GRAPH_ALLOC`, `emu64` segment/DL-stack widening, the audio `macro` stack-depth fix, `THA_alloc*`, `__osMalloc*`, `famicom_emu.c`, `sys_ucode.c`.
- The 32-bit build bans are gone (no `#error` in `pc_platform.h`, no `FATAL_ERROR` in the root `CMakeLists.txt`), and master's CI already covers more 64-bit targets than the PR's `build.yaml` (adding Linux aarch64, Windows arm64, iOS, Android).

### Genuinely missing, and load-bearing

1. **The foundational type fix** — `include/types.h`, `include/PR/ultratypes.h`, `include/dolphin/types.h` still define `s32` as `signed long` / `u32` as `unsigned long` (verified on master). On LP64 those are 64-bit. This is the single most important missing (A) change; it also blocks the `Mtx_t`/`TexRect`/`Gsetcolor` `s32_compat`/`u32_compat` fixes in `gbi.h`.
2. **`system.c`'s `_PC` relocation subsystem** — the `*_gc` GC-layout structs, `__WaveTouch_PC`, `Nas_BankOfsToAddr_Inner_PC`, and the parallel `uintptr_t` reloc tables for seq/bank/wave archive entries. Master still does in-place relocation with 32-bit DMA/wave APIs (`Nas_StartDma`, `__WaveTouch`, `Nas_WaveDmaCallBack`, `Nas_SetExtPointer` all still 32-bit). Biggest missing (A) item; most likely tied to the gyroid-audio crash.
3. **`mFileEntryDataPtrs` in the JKR archive classes** (Aram/Comp/Dvd/MemArchive + ArchivePri/Pub) — master has no parallel-pointer-array mechanism at all; `getAramAddress` is still `u32`.
4. **Truncated-pointer recovery** — `pc_gbi_ptr.h` / `pc_gbi_recover_ptr()` has no counterpart in master (master's `seg2k0` instead assumes pointers are never truncated). `pc_audio_ptr.h` is likewise absent but was dead code in the PR.
5. **Crash protection** — the VEH (Windows) / `sigaction` (POSIX) + `longjmp` safety net from `pc_main.c` is absent from master, as is the `uintptr_t pc_image_base` fix (verified still `unsigned int` in `pc_platform.h:101-102` and `aurora_main.cpp:84`) and the 48 MB `PC_MAIN_MEMORY_SIZE` on 64-bit (still 24 MB).
6. **ARAM/DVD address plumbing** — `dolphin/ar.h` (`ARQRequest::source/dest`, `ARStartDMA`, `ARAlloc`), `dolphin/ai.h` (`AIInitDMA`), `dolphin/os/OSUtil.h` (`OSRoundUp/Down32B`), `JKRAramBlock::mAddress`/`mHead/TailAddress`/memory pointers/`mainRamToAram`/`aramToMainRam`, `JKRArchive::mData` layout-preserving pad/parallel array, `JKRDecomp`/`JKRDvdAramRipper` address params, `jaudio_NES/cmdstack.h`, `dspproc.h`, `heapctrl.h`, `JUTException.h` (`long` params), plus smaller items: `bankread`/`waveread` `PTconvert`, `dspbuf.c`/`dspinterface.c`, `audiothread.c` message switch, `channel.c` `OS_BASE_CACHED` removals, `track.c`, `emusound.c`, `ar.c`/`arq.c`, `initial_menu.c` `OSMessage`, `data/model` `sizeof(Gfx)` display-list offsets, 64-bit heap enlargements (`audiomemory` 0x120000, `AGC` doubled sizes).
7. **The one clean miss in the game-code sweep** — `src/game/m_card.c` (three hunks, all still the truncating `(u32)` forms on master, lines 628/669/828). Worth porting as-is.

### Graphics-side gaps (need reconciliation, not verbatim application)

- `gbi.h`'s widened `uintptr_t w1` + `_GBI_SET_W1` machinery, `gs2dex.h` `ATTRIBUTE_ALIGN(8)`, and `emu64.hpp`'s `gfx_c` compact union + `resolved_imgaddr` are absent — but master covers the same ground with its sidecar design, so these need porting to master's conventions.
- `emu64.c`'s compact-Gfx machinery (`GFX_COMPACT`/`resolved_imgaddr`), `draw_rectangle` projection restore, `G_SHADE` fix, TEV skip, and the `mtx44[2][3]` perspective detection are absent.
- `m_font_main.c_inc` glyph fixes (vertex alpha 255, poly-mode gating, offscreen-rect clamp) are entirely absent from master — the one unaddressed (B) gap; `m_actor.c`'s culling disable was superseded by master's aspect-corrected `x_edge`.
- `gu.h`'s `FTOFIX32` still uses `(long)` on master (the `pc_mtx.c` fix did not carry over to the decomp lib).

### Bottom line for the migration plan

- **Do not merge PR #48 as-is.** Its mechanical layer largely duplicates work master already did differently, its graphics layer targets a deleted OpenGL renderer, and its form (widened-`w1` unions, `pc` union members) conflicts with master's sidecar/typedef design.
- **Port, adapted to master's conventions:** (1) the fixed-width `s32`/`u32` typedefs; (2) the `system.c` `_PC` audio relocation subsystem; (3) the JKR archive `mFileEntryDataPtrs` mechanism; (4) the remaining ARAM/DVD/audio address widening listed in §1.4/§1.3; (5) `m_card.c` verbatim; (6) `pc_image_base` → `uintptr_t`; (7) the `m_font_main.c_inc` glyph fixes.
- **Decide deliberately, don't inherit:** whether master's "never truncate" `seg2k0` design needs PR #48's `pc_gbi_recover_ptr` fallback, and whether the VEH/signal crash-protection net is wanted in the Aurora runtime.

## Appendix — key files named in the task

| File | Where it lands |
|---|---|
| `include/PR/gbi.h` | §2.1 — (B), PARTIAL on master (sidecar design instead of widened `w1`) |
| `include/PR/abi.h` | §1.3 — (A) audio, ALREADY (equivalent) via `host.address` sidecar |
| `include/types.h` | §1.1 — (A), MISSING |
| `pc/include/pc_gbi_ptr.h` | §1.2 — (A), new file, MISSING, no equivalent |
| `pc/include/pc_audio_ptr.h` | §1.2 — (A), new file, MISSING, dead code in the PR |
| `src/static/libforest/emu64/emu64.c` | §1.6 — (A) with (B) riders, PARTIAL |
| `src/static/jaudio_NES/internal/system.c` | §1.3 — (A), +626, PARTIAL; `_PC` subsystem MISSING |
| `include/libforest/emu64/emu64.hpp` | §2.1 — (B), PARTIAL |

## Sources

- PR diff: `git diff 7b4e0513...pr48-head` in `~/workspace/nookery` (branch `pr48-head`, commit `915fb86b`); API file list also saved in `~/workspace/nookery/audit-tmp/` (`files1-3.json`, `pr48.diff`, `filelist.txt`).
- Master spot-checks: `git grep` / `git show master:<path>` against master `1295ed19`; headline claims (types.h, `pc_image_base`, `m_card.c`, `seg2k0`, `AIInitDMA`, `recover_ptr`) re-verified directly by the auditor.
