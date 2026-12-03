# macOS-only Objective-C drawable probe for the black-screen diagnosis
# (pc/legacy-gl/legacy_gl_macos_diag.m). Pure Objective-C (.m) on
# purpose: there must be NO enable_language(OBJCXX) anywhere in this
# build. Enabling OBJCXX made CMake compile SDL's .m files as OBJCXX
# (clang++ -std=gnu++20), which clang rejects for Objective-C — and
# scoping that call to this subdirectory did NOT help, because the
# language is enabled build-wide at generate time. OBJC needs no
# enable_language call here: SDL's own .m files already have it enabled.
# On non-Apple platforms this file does nothing.
if (NOT APPLE)
    return()
endif()

add_library(legacy_gl_macos_diag STATIC legacy_gl_macos_diag.m)
target_include_directories(legacy_gl_macos_diag PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/glad/include)
# SDL headers (SDL_GetWindowProperties /
# SDL_PROP_WINDOW_COCOA_WINDOW_POINTER). AURORA_SDL3_TARGET is the SDL
# target Aurora's build provides (see the top-level CMakeLists).
target_link_libraries(legacy_gl_macos_diag PRIVATE ${AURORA_SDL3_TARGET})
