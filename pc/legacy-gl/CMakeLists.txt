# macOS-only drawable probe for the black-screen diagnosis
# (pc/legacy-gl/legacy_gl_macos_diag.c). Plain C on purpose: it talks
# to AppKit through the Objective-C runtime (objc_msgSend) instead of
# using the Objective-C language, so this build needs NO OBJC/OBJCXX
# language support at all. An Objective-C++ (.mm) version broke the
# build (OBJCXX made CMake compile SDL's .m files as OBJCXX), and a
# pure Objective-C (.m) version then failed at configure with
# CMAKE_OBJC_COMPILE_OBJECT unset. On non-Apple platforms this file
# does nothing.
if (NOT APPLE)
    return()
endif()

add_library(legacy_gl_macos_diag STATIC legacy_gl_macos_diag.c)
target_include_directories(legacy_gl_macos_diag PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/glad/include)
# SDL headers (SDL_GetWindowProperties /
# SDL_PROP_WINDOW_COCOA_WINDOW_POINTER). AURORA_SDL3_TARGET is the SDL
# target Aurora's build provides (see the top-level CMakeLists).
# The probe calls CGLGetCurrentContext / CGLGetParameter /
# CGLGetVirtualScreen directly (not through glad, which only loads GL
# entry points at runtime), so the OpenGL framework must be linked —
# without it the final link fails with undefined CGL symbols.
target_link_libraries(legacy_gl_macos_diag PRIVATE
    ${AURORA_SDL3_TARGET}
    "-framework OpenGL")
