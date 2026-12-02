/* legacy_gl_rmlui.cpp - GL RmlUi backend for the legacy-gl renderer.
 *
 * Implements the public aurora::rmlui API (<aurora/rmlui.hpp>) on top of
 * RmlUi's stock GL3 renderer and SDL system interface, rendering the UI
 * directly into the GL back buffer on top of the scene the legacy renderer
 * already drew that frame. The input handling below is adapted from
 * Aurora's WebGPU backend (extern/aurora/lib/rmlui.cpp): same touch
 * tracking, mouse capture and key mapping, but the coordinate mapping is
 * the GL one (whole framebuffer, no letterboxed present viewport).
 *
 * This translation unit must NOT include the legacy glad1 loader
 * (<glad/gl.h>) or any GL header: RmlUi ships its own glad2 loader
 * (Backends/RmlUi_Include_GL3.h), and the two loaders must never be
 * included in the same translation unit.
 */
#include "legacy_gl_rmlui.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include <RmlUi/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/FileInterface.h>
#include <RmlUi/Core/Log.h>
#include <RmlUi_Platform_SDL.h>
#include <RmlUi_Renderer_GL3.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_surface.h>

#include <aurora/aurora.h>
#include <aurora/input.hpp>
#include <aurora/rmlui.hpp>

#include "rmlui/FileInterface_SDL.h"
#include "rmlui/GlassFilter.hpp"
#include "rmlui/ImageEffects.hpp"
#include "rmlui/RuntimeTextureProvider.hpp"

namespace {

/* aurora::input is spelled `input::` in Aurora's own rmlui sources (they
 * live in namespace aurora::rmlui); alias it here so this file can use
 * the same spelling. */
namespace input = aurora::input;

class RenderInterface_GL;
class SystemInterface_GL;

Rml::Context* g_context = nullptr;
RenderInterface_GL* g_renderInterface = nullptr;
SystemInterface_GL* g_systemInterface = nullptr;
/* File interface, kept at namespace scope so RenderInterface_GL can use it
 * for PNG decoding (and so its lifetime is independent of the class). */
aurora::rmlui::FileInterface_SDL* g_fileInterface = nullptr;
float s_uiScale = 0.0f;
/* Stored for API parity with Aurora's backend; the stock GL3 renderer has
 * no shader for the "glass" backdrop filter, so the value is unused. */
Rml::Vector2f s_glassLightDir{-0.7071f, -0.7071f};

uint32_t s_pressedMouseButtons = 0;

constexpr size_t MaxTrackedTouches = 16;

struct TrackedTouch {
  SDL_FingerID id = 0;
  Rml::Vector2f position;
  Rml::Vector2f rmlPosition;
  Rml::Vector2f startPosition;
  Rml::ObserverPtr<Rml::Element> target;
  bool active = false;
};

std::array<TrackedTouch, MaxTrackedTouches> s_trackedTouches{};

/* Framebuffer size the RmlUi context covers: the whole window
 * framebuffer, not a letterboxed present viewport. */
Rml::Vector2i content_dimensions() noexcept {
  const auto size = aurora_get_window_size();
  const int width = static_cast<int>(size.fb_width != 0 ? size.fb_width : size.width);
  const int height = static_cast<int>(size.fb_height != 0 ? size.fb_height : size.height);
  return {std::max(1, width), std::max(1, height)};
}

void sync_context_metrics() noexcept {
  if (g_context == nullptr) {
    return;
  }
  const Rml::Vector2i dimensions = content_dimensions();
  if (g_context->GetDimensions() != dimensions) {
    g_context->SetDimensions(dimensions);
  }
  const float ratio = s_uiScale > 0.0f ? s_uiScale : aurora_get_window_size().scale;
  if (g_context->GetDensityIndependentPixelRatio() != ratio) {
    g_context->SetDensityIndependentPixelRatio(ratio);
  }
}

/* GL3 render interface with PNG texture loading. The stock renderer only
 * understands TGA; the UI uses PNG (the prelaunch logo), decoded with
 * SDL3's built-in PNG loader, mirroring Aurora's WebGPU render interface.
 * Textures are premultiplied: the GL3 renderer blends premultiplied. */
class RenderInterface_GL : public RenderInterface_GL3 {
public:
  Rml::TextureHandle LoadTexture(Rml::Vector2i& texture_dimensions, const Rml::String& source) override;
};

Rml::TextureHandle RenderInterface_GL::LoadTexture(Rml::Vector2i& texture_dimensions,
                                                   const Rml::String& source) {
  /* Runtime textures first (registered providers), as in Aurora's backend. */
  if (const auto runtimeTexture = aurora::rmlui::load_runtime_texture(source)) {
    constexpr size_t texelSize = 4;
    const size_t size =
        static_cast<size_t>(runtimeTexture->width) * static_cast<size_t>(runtimeTexture->height) * texelSize;
    if (runtimeTexture->width == 0 || runtimeTexture->height == 0 || runtimeTexture->rgba8.size() < size) {
      Rml::Log::Message(Rml::Log::LT_ERROR, "Runtime texture provider returned invalid texture!");
      return 0;
    }

    const auto* texels = reinterpret_cast<const Rml::byte*>(runtimeTexture->rgba8.data());
    std::vector<Rml::byte> premultiplied;
    if (!runtimeTexture->premultipliedAlpha) {
      premultiplied.assign(texels, texels + size);
      for (size_t offset = 0; offset < premultiplied.size(); offset += texelSize) {
        const uint8_t alpha = premultiplied[offset + 3];
        for (size_t channel = 0; channel < 3; ++channel) {
          premultiplied[offset + channel] = static_cast<uint8_t>(
              (static_cast<uint32_t>(premultiplied[offset + channel]) * static_cast<uint32_t>(alpha)) / 255);
        }
      }
      texels = premultiplied.data();
    }

    texture_dimensions.x = static_cast<int>(runtimeTexture->width);
    texture_dimensions.y = static_cast<int>(runtimeTexture->height);
    /* The stock GL3 GenerateTexture has no mipmap parameter; a runtime
     * texture asking for mipmaps gets a plain texture instead. No current
     * caller registers a runtime texture provider. */
    return GenerateTexture({texels, size}, texture_dimensions);
  }

  if (g_fileInterface == nullptr) {
    return 0;
  }
  const Rml::FileHandle file = g_fileInterface->Open(source);
  if (file == Rml::FileHandle{}) {
    return 0;
  }
  const size_t length = g_fileInterface->Length(file);
  std::vector<Rml::byte> data(length);
  const size_t read = g_fileInterface->Read(data.data(), length, file);
  g_fileInterface->Close(file);
  if (read != length || length == 0) {
    return 0;
  }

  SDL_IOStream* stream = SDL_IOFromMem(data.data(), length);
  if (stream == nullptr) {
    return 0;
  }
  SDL_Surface* loadedSurface = SDL_LoadPNG_IO(stream, true);
  if (loadedSurface == nullptr) {
    Rml::Log::Message(Rml::Log::LT_WARNING, "Failed to load image '%s': %s", source.c_str(), SDL_GetError());
    return 0;
  }
  SDL_Surface* rgbaSurface = SDL_ConvertSurface(loadedSurface, SDL_PIXELFORMAT_RGBA32);
  SDL_DestroySurface(loadedSurface);
  if (rgbaSurface == nullptr) {
    return 0;
  }

  const auto width = static_cast<uint32_t>(rgbaSurface->w);
  const auto height = static_cast<uint32_t>(rgbaSurface->h);
  std::vector<Rml::byte> rgba(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
  for (uint32_t row = 0; row < height; ++row) {
    const auto* src = static_cast<const uint8_t*>(rgbaSurface->pixels) +
                      static_cast<size_t>(row) * static_cast<size_t>(rgbaSurface->pitch);
    auto* dst = rgba.data() + static_cast<size_t>(row) * static_cast<size_t>(width) * 4;
    for (uint32_t x = 0; x < width; ++x) {
      const uint8_t alpha = src[x * 4 + 3];
      dst[x * 4 + 0] = static_cast<uint8_t>((static_cast<uint32_t>(src[x * 4 + 0]) * alpha) / 255);
      dst[x * 4 + 1] = static_cast<uint8_t>((static_cast<uint32_t>(src[x * 4 + 1]) * alpha) / 255);
      dst[x * 4 + 2] = static_cast<uint8_t>((static_cast<uint32_t>(src[x * 4 + 2]) * alpha) / 255);
      dst[x * 4 + 3] = alpha;
    }
  }
  SDL_DestroySurface(rgbaSurface);

  texture_dimensions.x = static_cast<int>(width);
  texture_dimensions.y = static_cast<int>(height);
  return GenerateTexture({rgba.data(), rgba.size()}, texture_dimensions);
}

/* SDL system interface with Aurora's keyboard handling: text input goes
 * through aurora::input::TextInputSession, with the caret rectangle mapped
 * through the GL viewport instead of Aurora's WebGPU present viewport. */
class SystemInterface_GL : public SystemInterface_SDL {
public:
  explicit SystemInterface_GL(SDL_Window* window) : SystemInterface_SDL(window) {}

  bool LogMessage(Rml::Log::Type type, const Rml::String& message) override {
    switch (type) {
    case Rml::Log::Type::LT_ERROR:
      std::fprintf(stderr, "[legacy-gl-rmlui] ERROR: %s\n", message.c_str());
      return false;
    case Rml::Log::Type::LT_ASSERT:
      std::fprintf(stderr, "[legacy-gl-rmlui] ASSERT: %s\n", message.c_str());
      return false;
    case Rml::Log::Type::LT_WARNING:
      std::fprintf(stderr, "[legacy-gl-rmlui] WARNING: %s\n", message.c_str());
      return true;
    default:
      std::fprintf(stderr, "[legacy-gl-rmlui] %s\n", message.c_str());
      return true;
    }
  }

  void ActivateKeyboard(Rml::Vector2f caret_position, float line_height) override;
  void DeactivateKeyboard() override { m_textSession.reset(); }

  void SetInputType(input::TextInputType type) noexcept { m_textInputType = type; }
  void SetInputLayer(input::LayerId layer) noexcept {
    if (m_inputLayer == layer) {
      return;
    }
    m_textSession.reset();
    m_inputLayer = layer;
  }

private:
  input::TextInputType m_textInputType = input::TextInputType::Text;
  input::LayerId m_inputLayer = 0;
  input::TextInputSession m_textSession;
  input::TextInputOptions m_textOptions;
};

void SystemInterface_GL::ActivateKeyboard(Rml::Vector2f caret_position, float line_height) {
  SDL_Window* sdlWindow = aurora_get_window();
  if (sdlWindow == nullptr) {
    return;
  }

  const AuroraWindowSize size = aurora_get_window_size();
  if (size.width == 0 || size.height == 0) {
    return;
  }
  Rml::Vector2i contentSize = content_dimensions();
  if (g_context != nullptr) {
    contentSize = g_context->GetDimensions();
  }
  if (contentSize.x <= 0 || contentSize.y <= 0) {
    return;
  }

  /* The UI covers the whole framebuffer; window (logical) coordinates
   * scale linearly onto content coordinates. */
  const float contentToWindowX = static_cast<float>(size.width) / static_cast<float>(contentSize.x);
  const float contentToWindowY = static_cast<float>(size.height) / static_cast<float>(contentSize.y);
  const float inputLineHeight = std::max(line_height * contentToWindowY, 1.0f);
  const SDL_Rect rect = {
      .x = static_cast<int>(std::lround(caret_position.x * contentToWindowX)),
      .y = static_cast<int>(std::lround(caret_position.y * contentToWindowY + inputLineHeight)),
      .w = 1,
      .h = static_cast<int>(std::lround(inputLineHeight)),
  };

  const auto* focus = g_context != nullptr ? g_context->GetFocusElement() : nullptr;
  const input::TextInputOptions options{
      .type = m_textInputType,
      .multiline = focus != nullptr && focus->GetTagName() == "textarea",
      .area = input::TextInputArea{rect, 0},
  };
  if (m_textSession.state() == input::TextInputState::Invalid) {
    m_textSession = input::TextInputSession(m_inputLayer, options);
  } else if (options != m_textOptions) {
    m_textSession.update(options);
  }
  m_textOptions = options;
}

} // namespace

/* --- Input handling, adapted from Aurora's WebGPU backend
 * (extern/aurora/lib/rmlui.cpp). Same touch tracking, mouse capture and
 * key mapping; only the coordinate mapping differs (whole framebuffer). --- */

namespace aurora::rmlui {

struct MappedPoint {
  Rml::Vector2f position;
  bool valid = false;
  bool inside = false;
};

MappedPoint map_window_point_to_content(float windowX, float windowY) noexcept {
  if (g_context == nullptr) {
    return {};
  }
  const auto size = aurora_get_window_size();
  const Rml::Vector2i contentSize = g_context->GetDimensions();
  if (size.width == 0 || size.height == 0 || contentSize.x <= 0 || contentSize.y <= 0) {
    return {};
  }
  const float x = windowX * static_cast<float>(contentSize.x) / static_cast<float>(size.width);
  const float y = windowY * static_cast<float>(contentSize.y) / static_cast<float>(size.height);
  return {.position = {x, y},
          .valid = true,
          .inside = x >= 0.f && y >= 0.f && x < static_cast<float>(contentSize.x) &&
                    y < static_cast<float>(contentSize.y)};
}

int rounded_content_coord(float value) noexcept { return static_cast<int>(std::floor(value)); }

bool mouse_button_tracked(uint8_t button) noexcept {
  return button < 32 && (s_pressedMouseButtons & (1u << button)) != 0;
}

void set_mouse_button_tracked(uint8_t button, bool tracked) noexcept {
  if (button >= 32) {
    return;
  }
  const uint32_t mask = 1u << button;
  if (tracked) {
    s_pressedMouseButtons |= mask;
  } else {
    s_pressedMouseButtons &= ~mask;
  }
}

TrackedTouch* find_tracked_touch(SDL_FingerID id) noexcept {
  for (auto& touch : s_trackedTouches) {
    if (touch.active && touch.id == id) {
      return &touch;
    }
  }
  return nullptr;
}

TrackedTouch* find_free_touch() noexcept {
  for (auto& touch : s_trackedTouches) {
    if (!touch.active) {
      return &touch;
    }
  }
  return nullptr;
}

Rml::TouchList touch_list(SDL_FingerID id, Rml::Vector2f position) {
  return {Rml::Touch{static_cast<Rml::TouchId>(id), position}};
}

void dispatch_touch_event(TrackedTouch& touch, const char* type, Rml::Vector2f position, bool inside,
                          Rml::Vector2f delta = {}) noexcept {
  if (touch.target == nullptr) {
    return;
  }

  Rml::Dictionary parameters;
  parameters["finger_id"] = touch.id;
  parameters["x"] = position.x;
  parameters["y"] = position.y;
  parameters["dx"] = delta.x;
  parameters["dy"] = delta.y;
  parameters["start_x"] = touch.startPosition.x;
  parameters["start_y"] = touch.startPosition.y;
  parameters["inside"] = inside;
  touch.target->DispatchEvent(type, parameters, true, true);
}

int key_modifiers(SDL_Keymod mod) noexcept {
  int modifiers = 0;
  if ((mod & SDL_KMOD_CTRL) != 0) {
    modifiers |= Rml::Input::KM_CTRL;
  }
  if ((mod & SDL_KMOD_SHIFT) != 0) {
    modifiers |= Rml::Input::KM_SHIFT;
  }
  if ((mod & SDL_KMOD_ALT) != 0) {
    modifiers |= Rml::Input::KM_ALT;
  }
  if ((mod & SDL_KMOD_GUI) != 0) {
    modifiers |= Rml::Input::KM_META;
  }
  if ((mod & SDL_KMOD_CAPS) != 0) {
    modifiers |= Rml::Input::KM_CAPSLOCK;
  }
  if ((mod & SDL_KMOD_NUM) != 0) {
    modifiers |= Rml::Input::KM_NUMLOCK;
  }
  if ((mod & SDL_KMOD_SCROLL) != 0) {
    modifiers |= Rml::Input::KM_SCROLLLOCK;
  }
  return modifiers;
}

using Pointer = input::InputEvent::PointerChanged;

// RmlUi's Process* functions return true while the event is still propagating.
InputResult input_result(bool stillPropagating, Rml::Element* target = nullptr) noexcept {
  return {.handled = !stillPropagating, .target = target};
}

InputResult process_mouse(const Pointer& pointer) noexcept {
  const MappedPoint mapped = map_window_point_to_content(pointer.position.x, pointer.position.y);
  const int modifiers = key_modifiers(pointer.modifiers);
  switch (pointer.phase) {
  case Pointer::Phase::Move:
    if (!mapped.inside) {
      g_context->ProcessMouseLeave();
      return {};
    }
    return input_result(g_context->ProcessMouseMove(rounded_content_coord(mapped.position.x),
                                                    rounded_content_coord(mapped.position.y), modifiers));
  case Pointer::Phase::Down: {
    if (!mapped.inside) {
      g_context->ProcessMouseLeave();
      return {};
    }
    g_context->ProcessMouseMove(rounded_content_coord(mapped.position.x), rounded_content_coord(mapped.position.y),
                                modifiers);
    Rml::Element* target = g_context->GetElementAtPoint(mapped.position);
    const bool stillPropagating =
        g_context->ProcessMouseButtonDown(RmlSDL::ConvertMouseButton(pointer.button), modifiers);
    set_mouse_button_tracked(pointer.button, true);
    SDL_CaptureMouse(true);
    return input_result(stillPropagating, target);
  }
  case Pointer::Phase::Up: {
    if (!mouse_button_tracked(pointer.button)) {
      return {};
    }
    if (mapped.inside) {
      g_context->ProcessMouseMove(rounded_content_coord(mapped.position.x), rounded_content_coord(mapped.position.y),
                                  modifiers);
    } else {
      g_context->ProcessMouseLeave();
    }
    const bool stillPropagating =
        g_context->ProcessMouseButtonUp(RmlSDL::ConvertMouseButton(pointer.button), modifiers);
    set_mouse_button_tracked(pointer.button, false);
    if (s_pressedMouseButtons == 0) {
      SDL_CaptureMouse(false);
    }
    return input_result(stillPropagating);
  }
  case Pointer::Phase::Cancel:
    return {};
  }
  return {};
}

void cancel_mouse() noexcept {
  g_context->ProcessMouseLeave();
  for (uint8_t button = 0; button < 32; ++button) {
    if (mouse_button_tracked(button)) {
      g_context->ProcessMouseButtonUp(RmlSDL::ConvertMouseButton(button), 0);
    }
  }
  if (s_pressedMouseButtons != 0) {
    s_pressedMouseButtons = 0;
    SDL_CaptureMouse(false);
  }
}

InputResult process_scroll(const input::InputEvent::Scroll& scroll) noexcept {
  if (!map_window_point_to_content(scroll.position.x, scroll.position.y).inside) {
    g_context->ProcessMouseLeave();
    return {};
  }
  return input_result(
      g_context->ProcessMouseWheel(Rml::Vector2f{scroll.delta.x, scroll.delta.y}, key_modifiers(scroll.modifiers)));
}

InputResult touch_down(SDL_FingerID id, const MappedPoint& mapped) noexcept {
  if (find_tracked_touch(id) != nullptr || !mapped.inside) {
    return {};
  }
  auto* tracked = find_free_touch();
  if (tracked == nullptr) {
    return {};
  }
  auto* target = g_context->GetElementAtPoint(mapped.position);
  Rml::Element* hit = target;
  if (target == nullptr) {
    target = g_context->GetRootElement();
  }
  *tracked = {
      .id = id,
      .position = mapped.position,
      .rmlPosition = mapped.position,
      .startPosition = mapped.position,
      .target = target->GetObserverPtr(),
      .active = true,
  };
  dispatch_touch_event(*tracked, TouchStartEvent, mapped.position, true);
  return input_result(g_context->ProcessTouchStart(touch_list(id, mapped.position), 0), hit);
}

InputResult touch_motion(SDL_FingerID id, const MappedPoint& mapped) noexcept {
  auto* tracked = find_tracked_touch(id);
  if (tracked == nullptr || !mapped.valid) {
    return {};
  }
  const Rml::Vector2f delta = mapped.position - tracked->position;
  tracked->position = mapped.position;
  dispatch_touch_event(*tracked, TouchMoveEvent, mapped.position, mapped.inside, delta);
  if (!mapped.inside) {
    return {};
  }
  tracked->rmlPosition = mapped.position;
  return input_result(g_context->ProcessTouchMove(touch_list(id, mapped.position), 0));
}

InputResult touch_up(SDL_FingerID id, const MappedPoint& mapped) noexcept {
  auto* tracked = find_tracked_touch(id);
  if (tracked == nullptr) {
    return {};
  }
  const auto position = mapped.valid ? mapped.position : tracked->position;
  const Rml::Vector2f delta = position - tracked->position;
  dispatch_touch_event(*tracked, TouchEndEvent, position, mapped.valid && mapped.inside, delta);
  const auto rmlPosition = tracked->rmlPosition;
  *tracked = {};
  return input_result(g_context->ProcessTouchEnd(touch_list(id, rmlPosition), 0));
}

void touch_cancel(TrackedTouch& tracked) noexcept {
  dispatch_touch_event(tracked, TouchCancelEvent, tracked.position, false);
  const auto id = tracked.id;
  const auto rmlPosition = tracked.rmlPosition;
  tracked = {};
  // RmlUi emulates touch cancel as a mouse-up. Leave first so it can't click.
  g_context->ProcessMouseLeave();
  g_context->ProcessTouchCancel(touch_list(id, rmlPosition));
}

InputResult process_touch(const Pointer& pointer) noexcept {
  const auto id = static_cast<SDL_FingerID>(pointer.pointer);
  const MappedPoint mapped = map_window_point_to_content(pointer.position.x, pointer.position.y);
  switch (pointer.phase) {
  case Pointer::Phase::Down:
    return touch_down(id, mapped);
  case Pointer::Phase::Move:
    return touch_motion(id, mapped);
  case Pointer::Phase::Up:
    return touch_up(id, mapped);
  case Pointer::Phase::Cancel:
    if (auto* tracked = find_tracked_touch(id)) {
      touch_cancel(*tracked);
    }
    return {};
  }
  return {};
}

void cancel_touches() noexcept {
  for (auto& touch : s_trackedTouches) {
    if (touch.active) {
      touch_cancel(touch);
    }
  }
}

/* --- Public aurora::rmlui API (see <aurora/rmlui.hpp>) --- */

Rml::Context* get_context() noexcept { return g_context; }

bool is_initialized() noexcept { return g_context != nullptr; }

void set_ui_scale(float scale) noexcept { s_uiScale = scale > 0.0f ? std::clamp(scale, 0.25f, 4.0f) : 0.0f; }

float get_ui_scale() noexcept { return s_uiScale; }

void set_glass_light_dir(float x, float y) noexcept {
  if (const float len = std::hypot(x, y); len > 1e-4f) {
    s_glassLightDir = {x / len, y / len};
  }
}

void set_input_type(input::TextInputType type) noexcept {
  if (g_systemInterface != nullptr) {
    g_systemInterface->SetInputType(type);
  }
}

void set_input_layer(input::LayerId layer) noexcept {
  if (g_systemInterface != nullptr) {
    g_systemInterface->SetInputLayer(layer);
  }
}

InputResult process_input(const input::InputEvent& event) noexcept {
  if (g_context == nullptr) {
    return {};
  }
  using Event = input::InputEvent;
  using Kind = input::InputSource::Kind;
  const Kind kind = event.source.kind;
  return event.payload.match(
      [&](const Event::KeyChanged& key) -> InputResult {
        const auto identifier = RmlSDL::ConvertKey(static_cast<int>(key.keycode));
        const int modifiers = key_modifiers(key.modifiers);
        if (!key.pressed) {
          return input_result(g_context->ProcessKeyUp(identifier, modifiers));
        }
        bool stillPropagating = g_context->ProcessKeyDown(identifier, modifiers);
        if (key.keycode == SDLK_RETURN || key.keycode == SDLK_KP_ENTER) {
          stillPropagating &= g_context->ProcessTextInput('\n');
        }
        return input_result(stillPropagating);
      },
      [&](const Event::TextInput& text) -> InputResult {
        return input_result(g_context->ProcessTextInput(Rml::String(text.text)));
      },
      [&](const Event::PointerChanged& pointer) -> InputResult {
        if (kind == Kind::Mouse) {
          return process_mouse(pointer);
        }
        if (kind == Kind::Touch) {
          return process_touch(pointer);
        }
        return {};
      },
      [&](const Event::Scroll& scroll) -> InputResult { return process_scroll(scroll); },
      [&](const Event::Cancelled&) -> InputResult {
        if (kind == Kind::Mouse) {
          cancel_mouse();
        } else if (kind == Kind::Touch) {
          cancel_touches();
        }
        return {};
      },
      [](const auto&) -> InputResult { return {}; });
}

} // namespace aurora::rmlui

/* --- Lifecycle (called from pc_legacy_gl_init/shutdown/end_frame) --- */

int legacy_gl_rmlui_initialize(void) {
  if (g_context != nullptr) {
    return 0;
  }
  SDL_Window* window = aurora_get_window();
  if (window == nullptr) {
    std::fprintf(stderr, "[legacy-gl-rmlui] aurora_get_window() returned null\n");
    return -1;
  }

  /* With RMLUI_GL3_CUSTOM_LOADER (see rmlui_gl_loader.h) this is a
   * no-op: the GL functions come from the legacy glad1 loader, loaded by
   * pc_legacy_gl_init() before this runs. The render interface's
   * constructor compiles its shaders, so it must be created after the GL
   * functions are loaded. (The stock SDL_GL3 backend loads RmlUi's
   * bundled glad2 here instead; that loader collides with glad1.) */
  Rml::String glMessage;
  if (!RmlGL3::Initialize(&glMessage)) {
    std::fprintf(stderr, "[legacy-gl-rmlui] RmlGL3::Initialize failed: %s\n", glMessage.c_str());
    return -1;
  }

  g_renderInterface = new RenderInterface_GL();
  if (!*g_renderInterface) {
    std::fprintf(stderr, "[legacy-gl-rmlui] RenderInterface_GL3 failed to initialise\n");
    RmlGL3::Shutdown();
    delete g_renderInterface;
    g_renderInterface = nullptr;
    return -1;
  }

  g_systemInterface = new SystemInterface_GL(window);
  g_fileInterface = new aurora::rmlui::FileInterface_SDL();

  Rml::SetSystemInterface(g_systemInterface);
  Rml::SetRenderInterface(g_renderInterface);
  Rml::SetFileInterface(g_fileInterface);

  Rml::Initialise();
  aurora::rmlui::register_image_effects();

  static aurora::rmlui::GlassFilterInstancer s_glassInstancer;
  Rml::Factory::RegisterFilterInstancer("glass", &s_glassInstancer);

  const Rml::Vector2i dimensions = content_dimensions();
  g_renderInterface->SetViewport(dimensions.x, dimensions.y);
  g_context = Rml::CreateContext("main", dimensions);
  if (g_context == nullptr) {
    std::fprintf(stderr, "[legacy-gl-rmlui] Rml::CreateContext failed\n");
    Rml::Shutdown();
    /* Delete the render interface before unloading the GL functions: its
     * destructor releases GL resources. */
    delete g_renderInterface;
    g_renderInterface = nullptr;
    RmlGL3::Shutdown();
    delete g_fileInterface;
    g_fileInterface = nullptr;
    delete g_systemInterface;
    g_systemInterface = nullptr;
    return -1;
  }

  sync_context_metrics();
  std::fprintf(stderr, "[legacy-gl-rmlui] RmlUi ready, context %dx%d\n", dimensions.x, dimensions.y);
  return 0;
}

void legacy_gl_rmlui_shutdown(void) {
  if (g_context == nullptr) {
    return;
  }

  s_trackedTouches = {};
  s_pressedMouseButtons = 0;
  Rml::Shutdown();
  /* Delete the render interface before unloading the GL functions: its
   * destructor releases GL resources. */
  delete g_renderInterface;
  g_renderInterface = nullptr;
  RmlGL3::Shutdown();
  delete g_fileInterface;
  g_fileInterface = nullptr;
  delete g_systemInterface;
  g_systemInterface = nullptr;
  g_context = nullptr;
}

void legacy_gl_rmlui_render_frame(void) {
  if (g_context == nullptr) {
    return;
  }

  sync_context_metrics();
  const Rml::Vector2i dimensions = g_context->GetDimensions();
  g_renderInterface->SetViewport(dimensions.x, dimensions.y);
  g_context->Update();
  /* BeginFrame backs up GL state, Render draws the UI layers, EndFrame
   * composites them onto the backbuffer and restores GL state. No Clear:
   * the scene is already in the back buffer. */
  g_renderInterface->BeginFrame();
  g_context->Render();
  g_renderInterface->EndFrame();
}
