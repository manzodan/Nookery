# OpenGL compatibility

## Context

- Target: OpenGL 3.3 Core Profile
- Window API: SDL2
- Loader: GLAD
- macOS framework: `OpenGL.framework`
- Target GPU: AMD Radeon HD 6630M
- Observed host OpenGL: 4.1

The macOS build sets SDL's major/minor version to 3.3 and requests a core
profile. GLAD loads the required functions dynamically.

## Required validation

- Confirm `SDL_GL_CreateContext()` succeeds on macOS.
- Confirm the reported context is OpenGL 3.3 or newer.
- Confirm no Metal, Vulkan, or D3D library is linked.
- Run shader compilation and framebuffer-completeness checks.
- Verify texture upload alignment and supported pixel formats.
- Exercise VAO/VBO creation and cleanup.
- Exercise display-list and nested-display-list rendering.
- Verify swap interval behavior.
- Capture representative title, interior, village, and transition scenes.

This document is not hardware evidence. The target Mac has not been used in
this Codespace session.
