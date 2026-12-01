# Nookery Intel macOS / OpenGL Port — Engineering Roadmap

**Target repository:** `manzodan/Nookery`  
**Working branch:** `intel-macos-opengl`  
**Upstream:** `flyngmt/Nookery`  
**Target machine:** Mid-2011 Intel Mac mini (`Macmini5,2`), macOS Monterey 12.7.6 via OpenCore Legacy Patcher, AMD Radeon HD 6630M (256 MB), 4 GB RAM  
**Primary objective:** Produce a genuinely playable native macOS build of the *Animal Crossing* GameCube decompilation using the legacy OpenGL renderer. This is not a renderer demo, compatibility experiment, or emulator wrapper.

---

## 1. Mission, scope, and non-negotiable constraints

### 1.1 Definition of success

The project is complete only when all of the following are true:

1. The repository builds from source on an Intel Mac running Monterey.
2. The resulting executable launches natively as `x86_64` and uses Apple's OpenGL framework.
3. The game can load the legally supplied game assets/ROM data expected by Nookery.
4. The game reaches interactive gameplay, accepts keyboard/controller input, renders continuously, and can be exited cleanly.
5. The build does not depend on Vulkan, Metal, D3D, Apple Silicon, or a modern GPU feature set unavailable on the target.
6. The build and runtime are repeatable from documented steps, with no hand-edited generated files required.
7. The port preserves upstream game logic as much as possible and isolates platform-specific changes.

A successful compile alone is not completion. A window opening or a static scene rendering is not completion.

### 1.2 Target platform facts

- Architecture: Intel `x86_64`.
- OS: macOS Monterey 12.7.6.
- GPU: AMD Radeon HD 6630M, 256 MB VRAM.
- The GPU's Apple driver has been observed to expose OpenGL 4.1, which is sufficient for a carefully constrained OpenGL 3.3 renderer.
- System memory: currently 4 GB. Minimize parallel compilation, avoid memory-heavy tools, and keep runtime allocations conservative.
- Build target should use a Monterey-compatible deployment target (initially 12.0 unless testing demonstrates another appropriate minimum).
- Do not assume Homebrew works on this machine. Do not make Homebrew the only supported dependency path.
- Do not assume SDL2, GCC, or a suitable `pkg-config` setup is already installed.
- Build must be Intel-only: `CMAKE_OSX_ARCHITECTURES=x86_64`.

### 1.3 Scope boundaries

In scope:
- Legacy Nookery source line containing the OpenGL 3.3 PC renderer.
- Intel/macOS portability.
- 64-bit host pointer correctness.
- macOS build system, input, filesystem, timing, and runtime compatibility.
- Performance tuning for the Radeon 6630M.

Out of scope unless absolutely required:
- Porting the modern Aurora renderer.
- Replacing the game with Dolphin or another emulator.
- A Vulkan/Metal renderer.
- A new game implementation or a toy/test-only renderer.
- Broad unrelated refactors of game logic.
- Requiring a newer Mac or a discrete modern GPU.

---

## 2. Current repository state and work already present

The branch `intel-macos-opengl` was created from the legacy OpenGL source line (`legacy-v0.9.3` ancestry), rather than the current mainline renderer. This is intentional: the newer renderer path is not the desired fit for the target GPU and operating system.

The branch currently contains preliminary portability work, including:

- An opt-in `PC_ALLOW_64BIT` CMake setting. This is only a gate to permit investigation; it does **not** mean the codebase is 64-bit safe.
- Apple OpenGL framework discovery/linking in `pc/CMakeLists.txt`.
- Fixed-width integer aliases for `TARGET_PC` in:
  - `include/PR/ultratypes.h`
  - `include/dolphin/types.h`
  - `include/types.h`
- Initial pointer-width corrections in:
  - `include/JSystem/JKernel/JKRHeap.h`
  - `src/static/JSystem/JKernel/JKRHeap.cpp`
  - `include/JSystem/JKernel/JKRExpHeap.h`
  - `src/static/JSystem/JKernel/JKRExpHeap.cpp`
- `build_macos.sh`, intended to configure an Intel-only Monterey build and compile conservatively.
- `BUILDING_MACOS.md` and `PORTING_STATUS.md`.
- README links to the macOS build notes.

These changes are scaffolding, not a working port. Do not describe the branch as buildable or playable until verified on a real target environment.

### 2.1 Known critical blocker: GBI pointer representation

The legacy graphics command representation assumes a 32-bit host:

- `include/PR/gbi.h` contains an assertion equivalent to `sizeof(void*) == sizeof(unsigned int)`.
- `Gfx` commands are currently 8 bytes.
- Some macros and static display-list initializers encode native pointers into 32-bit command words.
- `pc/src/pc_gbi_runtime.c` packs aligned pointers directly into a 32-bit word and uses a token-table path for some odd pointers.
- This is not a valid general pointer transport mechanism on a 64-bit process.
- The command interpreter and custom PC GX/OpenGL translation layer must agree on how pointer-bearing commands are represented and decoded.

**Do not** simply remove the static assertion, cast pointers to `u32`, truncate addresses, or increase `Gfx` size without migrating every producer and consumer consistently.

### 2.2 Upstream 64-bit work

A later upstream commit, `fbf5bd43a071c3e49e917a8779fdea8082030d5c`, contains a substantial 64-bit migration (roughly 164 files). The legacy OpenGL branch and that later source line have diverged. Treat the upstream work as a technical reference, not as a patch to merge wholesale.

Before reusing it:
- Identify the exact GBI representation changes.
- Identify all changes to display-list macros, pointer sidecars, matrix layouts, and command consumers.
- Determine which changes are renderer-independent and which depend on the newer renderer/game architecture.
- Backport narrowly, with tests and explicit compatibility notes.

---

## 3. Phase 0 — Establish a reliable baseline

### Objectives

1. Make the branch state and upstream ancestry explicit.
2. Record the exact source revision being ported.
3. Establish reproducible local/CI build diagnostics before changing core graphics structures.
4. Separate known pre-existing legacy build failures from regressions introduced by the port.

### Tasks

- [ ] Record the base commit and current branch HEAD in `PORTING_STATUS.md`.
- [ ] Record the exact upstream tag/branch and commit used as the legacy source.
- [ ] Confirm that the working tree is clean before each logical change.
- [ ] Inventory all build targets and generated source/code-generation steps in the legacy tree.
- [ ] Identify required ROM/assets and document expected directory names and file formats without distributing copyrighted assets.
- [ ] Record the intended compiler family and version. Prefer a supported Clang configuration if the source permits it; if GCC is required, document the exact GCC version and macOS toolchain requirements.
- [ ] Record CMake, SDL2, and `pkg-config` minimum versions.
- [ ] Add a diagnostic mode to the build script that prints compiler, SDK, architecture, CMake, SDL2, and OpenGL framework details.
- [ ] Ensure build logs are saved to a predictable path.
- [ ] Avoid running highly parallel builds on the 4 GB target; default to `-j1`.

### Deliverables

- `PORTING_STATUS.md` with a verified baseline.
- A dependency matrix listing tool, version, installation route, and verification command.
- A clean configure/build log from a known development environment (Codespace is useful for static analysis, but it cannot prove macOS compatibility).

### Acceptance criteria

- Anyone can identify the exact base source and current port state.
- The build process reports missing dependencies clearly.
- Baseline failures are reproducible and categorized.

---

## 4. Phase 1 — Full 64-bit audit and migration design

This phase is the highest-priority engineering task. The objective is to remove all assumptions that a host pointer fits into a 32-bit integer while preserving the original console/game data formats.

### 4.1 Audit all pointer/integer conversions

Search the entire repository, including headers, generated code, PC-specific code, static game code, and platform shims, for:

- Pointer-to-`u32`, `s32`, `int`, or `unsigned int` casts.
- Integer-to-pointer casts.
- Pointer arithmetic performed through 32-bit integer types.
- `sizeof(void*)` assertions.
- Structures that contain host pointers but are assumed to have console-sized layouts.
- Bitfields or packed structures that mix pointers and fixed-width values.
- Format strings that print pointers using integer formats.
- Serialization or hashing code that assumes 32-bit pointer values.
- Function-pointer conversions.
- Pointer values stored in display-list command words.
- Pointer values used as IDs or lookup keys.

Classify each result:

1. **Console ABI value:** Must remain a fixed-width integer because it models original hardware data.
2. **Host pointer:** Must use `uintptr_t`, `intptr_t`, or a real pointer.
3. **Token/handle:** Must use a defined handle type and a safe lookup table.
4. **Serialized address/offset:** Must use a documented offset/segment representation, not a process pointer.
5. **Potential bug:** Must be fixed or justified.

Create `docs/64BIT_AUDIT.md` (or equivalent) with file, line/function, classification, risk, and resolution.

### 4.2 Preserve console-width types

Do not globally replace every `u32` with `uintptr_t`. The original game and console interfaces rely on fixed-width values.

- Keep `u8/u16/u32/u64` and signed equivalents exactly sized.
- Use `uintptr_t` only for host address arithmetic and host pointer round-trips.
- Keep hardware register values, command words, file-format fields, and console ABI structures at their intended widths.
- Add compile-time assertions for critical widths.
- Document any host-only structure whose size differs from the original console structure.

### 4.3 Design the GBI pointer transport before implementation

Inspect and document at least:

- `include/PR/gbi.h`
- `pc/src/pc_gbi_runtime.c`
- `include/libforest/gbi_extensions.h`
- `src/static/libforest/emu64/emu64_utility.c`
- `src/static/libforest/emu64/emu64.hpp`
- PC-side GX command translation/interpreter files (locate all files that consume `Gfx` commands).
- All macros that create pointer-bearing commands or static display lists.
- All code that copies, compares, serializes, or iterates `Gfx` arrays.

Determine exactly which command types carry:
- vertex pointers,
- matrix pointers,
- display-list pointers,
- texture/image pointers,
- palette pointers,
- other host memory pointers.

The design must answer:

- Are pointers stored in a sidecar table indexed by command identity/index?
- Is the sidecar attached to a command buffer, or global?
- How are static display lists represented?
- How are nested display lists handled?
- How are commands copied or relocated?
- How does the sidecar behave when display-list memory is reused?
- How are pointer lifetimes guaranteed?
- Is the lookup thread-safe or explicitly single-threaded?
- How are invalid handles detected?
- How are command-buffer boundaries and capacity represented?
- How does the design avoid handle collisions and stale handles?

Prefer a design that preserves the legacy 8-byte `Gfx` command layout if feasible. If that is impossible, document the required ABI change and migrate all producers and consumers atomically.

### 4.4 Backport upstream pointer-sidecar work carefully

- [ ] Inspect upstream commit `fbf5bd43a071c3e49e917a8779fdea8082030d5c` and its complete changed-file list.
- [ ] Find the precise upstream implementation for pointer-bearing GBI commands.
- [ ] Compare old and new definitions of `Gfx`, command macros, and runtime helpers.
- [ ] Compare the upstream changes to the legacy OpenGL GX translation layer.
- [ ] Extract only the minimum compatible pieces.
- [ ] Do not merge the full upstream commit or copy unrelated changes.
- [ ] Record every adapted file and why the adaptation is safe.
- [ ] Keep a clear boundary between host-only metadata and console-format command words.

### 4.5 Implement and test pointer transport

Required tests:

- [ ] Encode/decode an ordinary heap pointer.
- [ ] Encode/decode an aligned pointer.
- [ ] Encode/decode an unaligned pointer if the API permits it.
- [ ] Encode/decode null.
- [ ] Encode/decode pointers above the 4 GB address boundary (on a 64-bit test host).
- [ ] Reject invalid and stale handles.
- [ ] Verify two simultaneous command buffers do not cross-reference each other's pointers.
- [ ] Verify nested display lists.
- [ ] Verify static display lists.
- [ ] Verify command-buffer copy/move/reallocation behavior.
- [ ] Verify pointer lifetime and cleanup.
- [ ] Run under AddressSanitizer where possible.

### Acceptance criteria

- No host pointer is truncated into a 32-bit integer.
- GBI producers and consumers use one consistent representation.
- Tests exercise real 64-bit addresses, not only low-address allocations.
- The legacy OpenGL renderer can consume the migrated command stream.

---

## 5. Phase 2 — Complete the 64-bit portability audit outside GBI

The current heap changes are only initial fixes. Audit the whole source tree.

### Areas to inspect

- JKR heap allocation, block headers, free lists, and range disposal.
- Memory arenas and custom allocators.
- File and archive readers.
- Resource managers and decompression paths.
- JSystem pointer arithmetic and alignment.
- Dolphin SDK compatibility shims.
- Audio buffers and DMA-like emulation.
- Thread/task structures.
- Callback and function-pointer storage.
- Texture, vertex, matrix, and display-list data.
- Save data and persistent file formats.
- Debug logging and assertions.
- Any use of `long` as a pointer-sized type (not portable between Windows and Unix-like 64-bit systems).

### Tasks

- [ ] Build a repository-wide pointer-cast report.
- [ ] Fix each host pointer issue using `uintptr_t` or a real pointer.
- [ ] Keep fixed-width console values fixed-width.
- [ ] Add overflow checks to size and allocation arithmetic.
- [ ] Check signed/unsigned conversions.
- [ ] Check assumptions about `long` size.
- [ ] Check alignment assumptions for 64-bit allocations.
- [ ] Check struct packing and static assertions.
- [ ] Check pointer arithmetic in `memcpy`, `memmove`, and custom allocators.
- [ ] Ensure pointer comparisons/subtractions occur only within valid object ranges where C/C++ semantics require it.

### Acceptance criteria

- The complete project compiles for 64-bit without pointer truncation warnings being suppressed.
- All remaining pointer/integer conversions are explicitly justified.
- Heap and resource-manager tests pass on 64-bit.

---

## 6. Phase 3 — macOS platform layer

The goal is to keep the legacy PC renderer and game logic while replacing or adapting Windows-specific assumptions.

### 6.1 Build-system audit

Inspect:
- Root `CMakeLists.txt`.
- `pc/CMakeLists.txt`.
- All included CMake modules.
- Compiler-specific flags.
- Source-file lists and platform conditionals.
- Generated code rules.
- Resource-copy/install rules.
- SDL2 discovery.
- OpenGL discovery and linking.

Tasks:

- [ ] Make macOS a first-class CMake target, not a Windows build with ad hoc flags.
- [ ] Keep Windows builds working where possible.
- [ ] Use `CMAKE_OSX_ARCHITECTURES=x86_64`.
- [ ] Set and verify the deployment target.
- [ ] Link Apple's OpenGL framework (`OpenGL.framework`) and SDL2 correctly.
- [ ] Remove Windows-only linker flags from the macOS target.
- [ ] Add appropriate macOS compile definitions.
- [ ] Verify framework search paths and SDK behavior.
- [ ] Ensure no Vulkan, D3D, or Metal library is required by this target.
- [ ] Ensure CMake does not silently select an ARM64-only dependency.
- [ ] Provide clear configure-time errors for missing dependencies.

### 6.2 Compiler compatibility

- [ ] Inventory compiler extensions and non-standard language features.
- [ ] Fix MSVC-only syntax/macros.
- [ ] Fix GCC/Clang attribute differences.
- [ ] Fix inline assembly that is x86-32-only or Windows-specific.
- [ ] Check calling-convention attributes.
- [ ] Check packed-structure behavior.
- [ ] Check `#pragma` usage.
- [ ] Resolve warning classes without globally disabling warnings.
- [ ] Confirm C and C++ language standards.
- [ ] Confirm the compiler and linker produce a Monterey-compatible executable.

### 6.3 SDL2 and window lifecycle

- [ ] Verify SDL2 video initialization.
- [ ] Create and destroy the application window cleanly.
- [ ] Handle window resize and drawable-size changes.
- [ ] Handle Retina/non-Retina scale correctly, even though the target monitor is 1080p.
- [ ] Handle focus loss and regain.
- [ ] Handle keyboard events.
- [ ] Handle controller hot-plugging.
- [ ] Handle quit events and clean shutdown.
- [ ] Avoid busy-wait loops that consume a full CPU core.
- [ ] Ensure the OpenGL context is created with the required profile/version.

### 6.4 Filesystem and macOS runtime behavior

- [ ] Replace assumptions about Windows path separators.
- [ ] Use filesystem APIs that work with spaces and Unicode paths.
- [ ] Avoid assuming the current working directory is the executable directory.
- [ ] Define a predictable resource/ROM lookup path.
- [ ] Handle case-sensitive and case-insensitive filesystems safely.
- [ ] Ensure file paths do not assume drive letters.
- [ ] Check dynamic-library loading and bundle-relative paths.
- [ ] Check permissions and executable bits.
- [ ] Check save/config directory behavior.
- [ ] Ensure no Windows DLL is required at runtime.

### Acceptance criteria

- The app creates a macOS window and OpenGL context.
- It can locate its runtime resources regardless of launch working directory.
- Input, resize, focus, and shutdown behavior work.
- No Windows-only dependency remains in the macOS target.

---

## 7. Phase 4 — OpenGL renderer compatibility and correctness

The Radeon HD 6630M exposes OpenGL 4.1 under the observed Apple driver, but the project should target the legacy renderer's actual minimum (expected OpenGL 3.3) and avoid unnecessary newer features.

### 7.1 Establish renderer requirements

- [ ] Identify the exact OpenGL version/profile requested at context creation.
- [ ] Inventory all OpenGL functions used by the renderer.
- [ ] Inventory GLSL shader versions and extensions.
- [ ] Identify any dependency on buffer storage, persistent mapping, bindless textures, compute shaders, or other newer functionality.
- [ ] Identify framebuffer, texture format, depth/stencil, and multisampling requirements.
- [ ] Identify required maximum texture sizes and texture-unit counts.
- [ ] Verify all required features exist in Apple's driver for this GPU.

### 7.2 Fix platform-specific OpenGL behavior

- [ ] Ensure the macOS OpenGL headers and framework are used.
- [ ] Remove Windows-only WGL code from the macOS path.
- [ ] Ensure GL function loading is correct on macOS.
- [ ] Check context profile attributes.
- [ ] Check GLSL shader compatibility.
- [ ] Check framebuffer completeness and supported formats.
- [ ] Check texture upload alignment and pixel-store state.
- [ ] Check VAO/VBO lifecycle and binding assumptions.
- [ ] Check swap interval/vsync handling.
- [ ] Check GL error handling in debug builds.
- [ ] Check resource cleanup on context destruction.

### 7.3 Renderer command compatibility

- [ ] Trace every GBI command that reaches the OpenGL translation layer.
- [ ] Confirm command parameters are decoded correctly after the 64-bit migration.
- [ ] Confirm pointer sidecar lookup is used wherever needed.
- [ ] Verify vertex, matrix, texture, palette, and display-list pointer lifetimes.
- [ ] Confirm nested display-list execution and state restoration.
- [ ] Confirm command ordering and synchronization.
- [ ] Verify no stale pointer tokens remain after buffer reuse.

### 7.4 Low-end GPU optimization

Do not prematurely reduce game fidelity to hide correctness issues. First make rendering correct; then profile.

Potential optimizations, only after profiling:
- Reduce internal render resolution if configurable.
- Disable or reduce MSAA.
- Use conservative texture formats and sizes.
- Avoid unnecessary framebuffer copies.
- Avoid synchronous GL readbacks.
- Minimize shader complexity and state changes.
- Avoid large transient allocations.
- Use a modest frame cap if thermal behavior requires it.
- Avoid heavy debug overlays in release builds.

### Acceptance criteria

- The actual game renderer initializes on the target GPU.
- No unsupported GL feature is silently assumed.
- Representative scenes render without GL errors, corruption, or crashes.
- Performance is measured and documented.

---

## 8. Phase 5 — Game data, resource loading, and runtime correctness

A native executable is not useful if it cannot load the game's data correctly.

### Tasks

- [ ] Trace the complete startup path from `main()` to game initialization.
- [ ] Document all expected ROM, asset, archive, and configuration paths.
- [ ] Confirm the legal user-provided game data format expected by this source version.
- [ ] Verify file size, endian, and alignment assumptions.
- [ ] Verify archive and resource parsing on a 64-bit host.
- [ ] Verify decompression libraries and output buffers.
- [ ] Verify texture and model resource lifetime.
- [ ] Verify audio resources and streaming paths.
- [ ] Verify save-data paths and write permissions.
- [ ] Verify missing/corrupt resource errors are actionable.
- [ ] Ensure the program does not require a Windows registry, DLL, or hard-coded drive path.
- [ ] Ensure the resource loader works when launched from Finder as well as from a terminal.

### Acceptance criteria

- Startup can locate and validate the required data.
- Resource loading completes without pointer corruption or alignment faults.
- Save/config writes go to a documented writable location.
- Missing data produces a clear message rather than a crash.

---

## 9. Phase 6 — Input, audio, timing, and gameplay loop

### Input

- [ ] Map keyboard input to the game's controls.
- [ ] Verify controller support through SDL2 GameController.
- [ ] Support common Xbox-style controllers where SDL2 recognizes them.
- [ ] Document button mapping and allow remapping if the existing project supports it.
- [ ] Test analog stick dead zones and trigger ranges.
- [ ] Handle controller disconnect/reconnect.
- [ ] Ensure keyboard input remains usable without a controller.

### Audio

- [ ] Identify the audio backend used by the legacy PC port.
- [ ] Verify it compiles and links on macOS.
- [ ] Verify sample rate, channel layout, and buffer format.
- [ ] Avoid audio callback allocations and blocking operations.
- [ ] Check audio timing drift and underruns.
- [ ] Verify pause, resume, and shutdown.
- [ ] Test with the target machine's actual audio device.

### Timing and synchronization

- [ ] Check assumptions about Windows timers and sleep functions.
- [ ] Use portable monotonic timing.
- [ ] Verify game tick rate and frame pacing.
- [ ] Check frame delta clamping and pause/resume behavior.
- [ ] Avoid CPU spinning.
- [ ] Ensure audio and game simulation do not drift.

### Gameplay validation

- [ ] Reach the title/start screen.
- [ ] Start a new game or load a valid save.
- [ ] Confirm player movement and camera control.
- [ ] Confirm scene transitions.
- [ ] Confirm NPCs and world objects update.
- [ ] Confirm collision and interaction.
- [ ] Confirm menus and text render.
- [ ] Confirm audio effects and music.
- [ ] Confirm save and reload.
- [ ] Run for at least 30 minutes and check for leaks/crashes.
- [ ] Test a clean shutdown and subsequent relaunch.

### Acceptance criteria

The game is actually playable for a sustained session, not merely booting into a static scene.

---

## 10. Phase 7 — Memory and performance tuning for the target Mac mini

The target machine has only 4 GB RAM and a 256 MB GPU. Performance work must be evidence-based.

### Tasks

- [ ] Measure baseline process memory at startup, title screen, and gameplay.
- [ ] Measure peak memory during resource loading.
- [ ] Measure CPU use and frame time.
- [ ] Measure GPU-bound versus CPU-bound behavior where possible.
- [ ] Identify large allocations and avoid avoidable copies.
- [ ] Check for memory leaks during scene transitions.
- [ ] Keep compilation single-threaded on the target machine.
- [ ] Ensure the game does not allocate large unnecessary caches.
- [ ] Verify texture/resource cache eviction if applicable.
- [ ] Add optional conservative graphics settings only where the renderer supports them safely.
- [ ] Avoid promising a frame rate before testing the actual target.

### Suggested performance test scenes

- Title/menu.
- Interior scene.
- Outdoor village scene with several characters/objects.
- Camera movement and scene transition.
- A sustained 30-minute session.

### Acceptance criteria

- No out-of-memory termination during ordinary play.
- No unbounded memory growth.
- Frame rate and frame pacing are measured and documented.
- Any quality/performance presets are tied to measured results.

---

## 11. Phase 8 — Testing strategy and automation

A Codespace is valuable for code search, review, and Linux-side static checks. It cannot certify macOS framework linking, Apple OpenGL driver behavior, or Radeon 6630M performance. Keep those test categories separate.

### 11.1 Automated checks suitable for Codespaces/Linux

- [ ] CMake configure/build where dependencies permit.
- [ ] Formatting/linting for touched files.
- [ ] Static analysis for pointer truncation and suspicious casts.
- [ ] Unit tests for pointer-handle/sidecar logic.
- [ ] Unit tests for heap arithmetic.
- [ ] Unit tests for resource path handling.
- [ ] Compile-time assertions for integer widths and structure assumptions.
- [ ] CI job that ensures non-macOS builds have not been accidentally broken.

### 11.2 macOS-specific checks

- [ ] Intel x86_64 configure.
- [ ] Intel x86_64 compile/link.
- [ ] Confirm executable architecture using `file`/`lipo`.
- [ ] Confirm OpenGL framework linkage.
- [ ] Confirm SDL2 linkage and runtime loading.
- [ ] Confirm OpenGL context version/profile.
- [ ] Confirm renderer startup.
- [ ] Confirm real game data loading.
- [ ] Confirm actual gameplay.
- [ ] Confirm save/reload and sustained session.

### 11.3 Test artifacts

Store:
- Compiler and CMake versions.
- Full configure/build logs.
- `file`/`otool -L` output for the executable.
- OpenGL vendor/renderer/version strings.
- Runtime logs.
- Screenshots or short recordings of actual gameplay.
- Performance measurements and test scene description.

Do not store copyrighted ROM/game assets in the repository or CI artifacts.

---

## 12. Phase 9 — Documentation, release packaging, and maintenance

### Documentation to maintain

- `BUILDING_MACOS.md`: verified prerequisites, dependency installation alternatives, build commands, runtime setup, troubleshooting.
- `PORTING_STATUS.md`: current phase, completed work, blockers, and test evidence.
- `docs/64BIT_AUDIT.md`: pointer and ABI audit.
- `docs/OPENGL_COMPATIBILITY.md`: GL/GLSL requirements and target GPU findings.
- `docs/TESTING_MACOS.md`: exact target-machine test procedure and results.

### Packaging tasks

- [ ] Decide whether to distribute a plain executable or `.app` bundle.
- [ ] Bundle or locate SDL2 according to its license and macOS conventions.
- [ ] Set bundle identifier and application metadata if creating an app bundle.
- [ ] Include required non-copyrighted support files.
- [ ] Do not bundle game ROM/assets unless redistribution is explicitly lawful.
- [ ] Ensure paths work from Finder.
- [ ] Document Gatekeeper/quarantine behavior without advising users to bypass security indiscriminately.
- [ ] Document how to update/rebuild from source.

### Release criteria

- Reproducible build on the target Intel Mac.
- Verified gameplay.
- Clear known-issues list.
- No unlicensed game data included.
- No claims of compatibility beyond tested hardware/OS combinations.

---

## 13. Recommended execution order

Do not work on every subsystem simultaneously. The critical path is:

1. **Baseline and source inventory.**
2. **GBI pointer representation design.**
3. **GBI sidecar/handle implementation and tests.**
4. **Remaining 64-bit pointer audit and fixes.**
5. **Compile-time ABI and structure fixes.**
6. **macOS CMake/compiler/platform layer.**
7. **OpenGL context and renderer compatibility.**
8. **Game resource loading.**
9. **Input, audio, and timing.**
10. **Actual gameplay validation.**
11. **Performance tuning on the Mac mini.**
12. **Packaging and documentation.**

Do not spend time polishing menus, adding graphics settings, or packaging an app bundle while the GBI pointer model is still unsafe.

---

## 14. Copilot/Codespace working instructions

Use these instructions as the operating contract for an AI coding agent working in this repository.

### 14.1 Repository discipline

- Work only in `manzodan/Nookery`, branch `intel-macos-opengl`, unless explicitly instructed otherwise.
- Read `PORTING_STATUS.md`, `BUILDING_MACOS.md`, and this roadmap before making changes.
- Inspect the current implementation before editing. Do not assume this roadmap describes code that has not yet been committed.
- Do not replace the legacy OpenGL source line with the modern Aurora renderer.
- Do not merge the large upstream 64-bit migration wholesale.
- Prefer small, reviewable commits grouped by one technical concern.
- Preserve existing Windows functionality unless a change is intentionally platform-specific.
- Update `PORTING_STATUS.md` after each meaningful milestone.
- Add tests for low-level pointer, memory, and ABI changes.
- Never claim that a change compiles or runs unless the relevant command was actually executed successfully.

### 14.2 Technical safety rules

- Never remove a pointer-size assertion merely to get past compilation.
- Never truncate a host pointer into `u32`.
- Never globally change console ABI types to `uintptr_t`.
- Never change `sizeof(Gfx)` or its layout without auditing every producer, consumer, macro, static display list, and renderer path.
- Never assume a pointer sidecar works until lifetime, copying, nested lists, static lists, and multiple command buffers are tested.
- Never suppress all warnings to hide 64-bit issues.
- Never make Vulkan, Metal, or D3D a requirement for the Intel Mac target.
- Do not make Homebrew the sole dependency installation route.
- Do not add copyrighted ROMs/assets to Git.

### 14.3 How to approach each task

For each task:

1. State the concrete problem and identify affected files.
2. Trace both the data producer and every consumer.
3. Explain the proposed representation/API and why it preserves the console ABI.
4. Implement the smallest coherent change.
5. Add a test that would fail under the old behavior.
6. Run the relevant checks available in the Codespace.
7. State which checks were not possible because the environment is Linux rather than macOS.
8. Update the relevant documentation.
9. Commit with a descriptive message.
10. Report remaining risks and the next dependency in the critical path.

### 14.4 First Copilot assignment

Start with **Phase 1 only**. Do not attempt to make the entire project compile in one giant change.

Produce:
- A complete map of `Gfx` and GBI pointer-bearing commands in the legacy branch.
- A list of every function/macro that encodes or decodes those pointers.
- A comparison with the upstream 64-bit migration commit.
- A proposed sidecar/handle design that is compatible with the legacy OpenGL renderer.
- A list of all affected files and migration order.
- Unit-test cases for pointer transport.
- A written decision on whether the legacy 8-byte `Gfx` layout can be preserved.

Do not implement the full migration until the design and consumer inventory are complete. Then implement the GBI migration in small commits, with tests.

---

## 15. Definition-of-done checklist

The port may be called complete only when every mandatory item below is checked and backed by evidence.

### Source and ABI
- [ ] No unsafe host pointer truncation remains.
- [ ] Console fixed-width types remain correct.
- [ ] GBI pointer transport is correct on 64-bit.
- [ ] Static and dynamic display lists work.
- [ ] Nested display lists work.
- [ ] Heap/resource manager behavior is correct.

### Build and platform
- [ ] Intel x86_64 build succeeds on Monterey.
- [ ] Apple OpenGL framework is linked.
- [ ] SDL2 loads and works.
- [ ] No Vulkan/Metal/D3D dependency is required.
- [ ] Runtime resource paths work from terminal and Finder.

### Rendering and game
- [ ] OpenGL context meets the renderer requirements.
- [ ] Actual game assets load.
- [ ] Title screen renders.
- [ ] Gameplay is interactive.
- [ ] Input works.
- [ ] Audio works.
- [ ] Save/reload works.
- [ ] Sustained session completes without crash or runaway memory growth.

### Quality and documentation
- [ ] Automated tests pass.
- [ ] Target Mac test evidence is recorded.
- [ ] Performance limitations are measured and documented.
- [ ] Build instructions are reproducible.
- [ ] No copyrighted ROM/assets are included in the repository.

---

## 16. Final engineering note

The central risk is not whether macOS can create an OpenGL window. The target GPU's observed OpenGL support is adequate for a legacy OpenGL renderer in principle. The central risk is that this codebase's legacy graphics command and memory model was written around 32-bit host pointers. That must be corrected without corrupting the original console-width data structures or breaking the custom GX-to-OpenGL translation path.

Treat the GBI pointer migration as the first major engineering milestone. Once that is correct, the remaining work can be addressed as a conventional Intel macOS port: compiler/build integration, platform APIs, OpenGL compatibility, resource loading, input/audio, and target-hardware validation.
