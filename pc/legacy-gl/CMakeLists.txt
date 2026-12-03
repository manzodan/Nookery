# macOS-only Objective-C++ drawable probe for the black-screen diagnosis
# (pc/legacy-gl/legacy_gl_macos_diag.mm). Kept in its own directory so
# enable_language(OBJCXX) is scoped here: enabling OBJCXX at the top
# level leaked into SDL's build and broke its .m files (clang rejects
# '-std=gnu++20' with 'Objective-C'), which failed Danny's build on
# 2026-12-02. On non-Apple platforms this file does nothing.
if (NOT APPLE)
    return()
endif()

enable_language(OBJCXX)

add_library(legacy_gl_macos_diag STATIC legacy_gl_macos_diag.mm)
target_include_directories(legacy_gl_macos_diag PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/glad/include)
# SDL headers (SDL_GetWindowProperties /
# SDL_PROP_WINDOW_COCOA_WINDOW_POINTER). AURORA_SDL3_TARGET is the SDL
# target Aurora's build provides (see the top-level CMakeLists).
target_link_libraries(legacy_gl_macos_diag PRIVATE ${AURORA_SDL3_TARGET})
