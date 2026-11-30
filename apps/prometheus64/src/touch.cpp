#include "touch.hpp"

#include <algorithm>
#include <cmath>

#include "input.hpp"
#include "ui.hpp"

namespace p64 {

void TouchControls::set_layout(Layout layout) {
  if (layout == layout_) return;
  layout_ = layout;
  place();
}

void TouchControls::resize(int width, int height) {
  if (width == width_ && height == height_) return;
  width_ = width;
  height_ = height;
  place();
}

void TouchControls::place() {
  buttons_.clear();
  if (width_ <= 0 || height_ <= 0) return;
  const float W = static_cast<float>(width_), H = static_cast<float>(height_);
  // One unit: a ninth of the height (a thumb's width on a phone held sideways), less on a wide tablet.
  const float u = std::min(H / 9.0f, W / 16.0f);
  pad_r_ = 1.75f * u;
  pad_x_ = 0.55f * u + pad_r_;
  pad_y_ = H - 0.75f * u - pad_r_;
  // A and B as on a GBA: A up and to the right of B.
  const float face = 1.9f * u;
  buttons_.push_back({kA, W - 1.4f * u, H - 3.2f * u, face, face, "A", true});
  buttons_.push_back({kB, W - 3.5f * u, H - 2.1f * u, face, face, "B", true});
  // Start and Select: small, low in the middle, as on the console.
  buttons_.push_back({kZ, W / 2 - 1.35f * u, H - 0.55f * u, 2.2f * u, 0.75f * u, "SELECT", false});
  buttons_.push_back({kStart, W / 2 + 1.35f * u, H - 0.55f * u, 2.2f * u, 0.75f * u, "START", false});
  if (layout_ == Layout::Gba) {
    // L and R in the top corners, below the Menu button.
    buttons_.push_back({kL, 1.9f * u, 2.1f * u, 3.0f * u, 1.1f * u, "L", false});
    buttons_.push_back({kR, W - 1.9f * u, 2.1f * u, 3.0f * u, 1.1f * u, "R", false});
  }
}

uint32_t TouchControls::at(float x, float y) const {
  uint32_t bits = 0;
  // The D-pad: anywhere in a generous circle around it; the direction from its centre, in eight
  // parts, with a small dead centre.
  const float dx = x - pad_x_, dy = y - pad_y_, d = std::hypot(dx, dy);
  if (d < pad_r_ * 1.35f) {
    if (d < pad_r_ * 0.22f) return 0;
    const float a = std::atan2(dy, dx);  // y down: positive angles point down
    const float eighth = 3.14159265f / 4.0f;
    const int sector = static_cast<int>(std::lround(a / eighth));  // -4..4, 0 = right
    switch ((sector + 8) % 8) {
      case 0: bits |= 1u << kDRight; break;
      case 1: bits |= 1u << kDRight | 1u << kDDown; break;
      case 2: bits |= 1u << kDDown; break;
      case 3: bits |= 1u << kDDown | 1u << kDLeft; break;
      case 4: bits |= 1u << kDLeft; break;
      case 5: bits |= 1u << kDLeft | 1u << kDUp; break;
      case 6: bits |= 1u << kDUp; break;
      case 7: bits |= 1u << kDUp | 1u << kDRight; break;
    }
    return bits;
  }
  // A button: inside it, with some room around (fingers are wide); the nearest if two are close.
  float best = 1e9f;
  int found = -1;
  for (std::size_t i = 0; i < buttons_.size(); ++i) {
    const Button& b = buttons_[i];
    const float hx = b.w / 2 * 1.25f, hy = b.h / 2 * 1.25f;
    const float ox = (x - b.x) / hx, oy = (y - b.y) / hy;
    const float dist = b.round ? std::hypot(ox, oy) : std::max(std::abs(ox), std::abs(oy));
    if (dist <= 1.0f && dist < best) {
      best = dist;
      found = static_cast<int>(i);
    }
  }
  if (found >= 0) bits |= 1u << buttons_[static_cast<std::size_t>(found)].bit;
  return bits;
}

bool TouchControls::hits(float x, float y) const { return at(x, y) != 0 || std::hypot(x - pad_x_, y - pad_y_) < pad_r_ * 1.35f; }

bool TouchControls::handle(const SDL_Event& e) {
  if (e.type != SDL_EVENT_FINGER_DOWN && e.type != SDL_EVENT_FINGER_MOTION && e.type != SDL_EVENT_FINGER_UP &&
      e.type != SDL_EVENT_FINGER_CANCELED) {
    return false;
  }
  const float x = e.tfinger.x * static_cast<float>(width_), y = e.tfinger.y * static_cast<float>(height_);
  if (e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_CANCELED) {
    const bool had = fingers_.erase(e.tfinger.fingerID) > 0;
    return had;
  }
  if (e.type == SDL_EVENT_FINGER_DOWN) {
    if (!hits(x, y)) return false;  // a touch elsewhere (the Menu button, the picture) isn't ours
    fingers_[e.tfinger.fingerID] = at(x, y);
    return true;
  }
  // Motion: a finger that started on a control follows to whatever it is on now.
  auto it = fingers_.find(e.tfinger.fingerID);
  if (it == fingers_.end()) return false;
  it->second = at(x, y);
  return true;
}

void TouchControls::release_all() { fingers_.clear(); }

uint32_t TouchControls::buttons() const {
  uint32_t bits = 0;
  for (const auto& [id, b] : fingers_) bits |= b;
  return bits;
}

void TouchControls::draw(Ui& ui) const {
  const uint32_t held = buttons();
  const Color base = rgb(0xFFFFFF, 0.13f), pressed = rgb(0xFFFFFF, 0.32f), edge = rgb(0xFFFFFF, 0.35f),
              label = rgb(0xFFFFFF, 0.75f);
  // The D-pad: a cross of two bars in a faint circle; the pressed arms lit.
  const float r = pad_r_, arm = r * 0.62f, thick = r * 0.6f;
  ui.rect(pad_x_ - r, pad_y_ - r, 2 * r, 2 * r, rgb(0xFFFFFF, 0.05f), r);
  auto arm_rect = [&](float x, float y, float w, float h, int bit) {
    ui.rect(x, y, w, h, (held & (1u << bit)) ? pressed : base, thick * 0.25f);
  };
  arm_rect(pad_x_ - thick / 2, pad_y_ - r * 0.95f, thick, arm, kDUp);
  arm_rect(pad_x_ - thick / 2, pad_y_ + r * 0.95f - arm, thick, arm, kDDown);
  arm_rect(pad_x_ - r * 0.95f, pad_y_ - thick / 2, arm, thick, kDLeft);
  arm_rect(pad_x_ + r * 0.95f - arm, pad_y_ - thick / 2, arm, thick, kDRight);
  ui.rect(pad_x_ - thick / 2, pad_y_ - thick / 2, thick, thick, base, 0);
  for (const Button& b : buttons_) {
    const bool on = (held & (1u << b.bit)) != 0;
    const float radius = b.round ? b.w / 2 : b.h / 2;
    ui.rect(b.x - b.w / 2, b.y - b.h / 2, b.w, b.h, on ? pressed : base, radius);
    ui.outline(b.x - b.w / 2, b.y - b.h / 2, b.w, b.h, edge, radius, std::max(1.5f, b.h * 0.03f));
    const float size = b.round ? b.h * 0.42f : b.h * 0.42f;
    ui.text(b.x, b.y - size * 0.62f, b.label, size, label, true, Align::Center);
  }
}

}  // namespace p64
