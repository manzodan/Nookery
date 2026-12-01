# macOS target testing procedure

## Build checks

1. Run `bash build_macos.sh --diagnostics`.
2. Confirm configure/build logs under `pc/build-macos/logs/`.
3. Confirm architecture with `file pc/build-macos/bin/AnimalCrossing`.
4. Confirm the executable is `x86_64`, not a universal or ARM64 binary.
5. Inspect framework and library dependencies with `otool -L`.

## Runtime checks

1. Launch the executable with a legally obtained GAFE01 Rev 0 disc image.
2. Place the image in `pc/build-macos/bin/rom/`.
3. Confirm missing-data errors are actionable.
4. Confirm the title screen, title-to-game transition, movement, camera,
   menus, text, audio, save, reload, and clean shutdown.
5. Run a sustained session for at least 30 minutes.
6. Record OpenGL vendor, renderer, version, and shader/runtime logs.

## Evidence that cannot be produced in this Codespace

- macOS framework linking
- Intel Monterey process launch
- Apple OpenGL 4.1/legacy renderer behavior
- Radeon HD 6630M performance
- SDL2 controller/audio behavior on the target Mac
- Real disc-image loading and sustained gameplay
