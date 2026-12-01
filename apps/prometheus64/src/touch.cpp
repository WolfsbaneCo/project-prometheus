#include "touch.hpp"

#include <algorithm>
#include <cmath>

#include "input.hpp"
#include "ui.hpp"

namespace p64 {

void TouchControls::configure(const Setup& setup) {
  if (setup == setup_) return;
  setup_ = setup;
  place();
}

void TouchControls::place() {
  buttons_.clear();
  const Setup& s = setup_;
  if (s.width <= 0 || s.height <= 0) return;
  const float dp = s.density, k = s.scale;
  const Area& a = s.area;
  const Area& safe = s.safe;
  const bool gba = s.layout == Layout::Gba;
  const float margin = 18 * dp;
  // The secondary buttons: shoulder buttons (L, R), Start and Select, Menu and Fast-forward.
  const float shoulder_w = 96 * dp * k, shoulder_h = 42 * dp * k;
  const float small_w = 74 * dp * k, small_h = 32 * dp * k;
  const float app_w = 62 * dp, app_h = 38 * dp;
  float r;  // the D-pad's radius
  float fx, fy;  // the centre of A and B
  if (!s.upright) {
    // Sideways: the clusters in the bottom corners, the app's buttons in the top ones. The D-pad is
    // about 145 dp across (a thumb's reach), less on a short screen.
    r = std::min(72 * dp * k, (safe.h - shoulder_h - 3 * margin) * 0.36f);
    pad_x_ = safe.x + margin + r;
    pad_y_ = safe.y + safe.h - margin - r;
    fx = safe.x + safe.w - margin - r;
    fy = pad_y_;
    if (gba) {
      buttons_.push_back({kL, pad_x_, pad_y_ - r - margin - shoulder_h / 2, shoulder_w, shoulder_h, "L", false});
      buttons_.push_back({kR, fx, fy - r - margin - shoulder_h / 2, shoulder_w, shoulder_h, "R", false});
    }
    const float low = safe.y + safe.h - margin * 0.7f - small_h / 2;
    buttons_.push_back({kZ, pad_x_ + r + margin + small_w / 2, low, small_w, small_h, "SELECT", false});
    buttons_.push_back({kStart, fx - r - margin - small_w / 2, low, small_w, small_h, "START", false});
    const float top = safe.y + margin * 0.7f + app_h / 2;
    buttons_.push_back({kFastBit, safe.x + margin + app_w / 2, top, app_w, app_h, "", false});
    buttons_.push_back({kMenuBit, safe.x + safe.w - margin - app_w / 2, top, app_w, app_h, "", false});
    message_y_ = safe.y + margin * 0.7f;
  } else {
    // Upright: the space below the picture, laid out from the bottom up, where the thumbs rest
    // (Lemuroid does the same): Start and Select at the bottom, the two clusters just above them, L
    // and R over the clusters. The app's buttons sit in the top corners, under the picture; messages
    // go in the space between them and the clusters.
    const float bottom = std::min(a.y + a.h, safe.y + safe.h);
    const float low = bottom - margin * 0.6f - small_h / 2;
    const float top_band = margin * 0.6f + app_h + margin * 0.6f;
    const float shoulders = gba ? shoulder_h + margin * 0.8f : 0;
    const float base = low - small_h / 2 - margin * 0.5f;  // the clusters' lowest point
    const float room = base - (a.y + top_band) - shoulders;
    r = std::max(1.0f, std::min({72 * dp * k, room / 2, a.w * 0.21f}));
    pad_x_ = a.x + margin + r;
    pad_y_ = base - r;
    fx = a.x + a.w - margin - r;
    fy = pad_y_;
    if (gba) {
      const float sy = pad_y_ - r - margin * 0.8f - shoulder_h / 2;
      buttons_.push_back({kL, pad_x_, sy, shoulder_w, shoulder_h, "L", false});
      buttons_.push_back({kR, fx, sy, shoulder_w, shoulder_h, "R", false});
    }
    const float app_y = a.y + margin * 0.6f + app_h / 2;
    buttons_.push_back({kFastBit, a.x + margin + app_w / 2, app_y, app_w, app_h, "", false});
    buttons_.push_back({kMenuBit, a.x + a.w - margin - app_w / 2, app_y, app_w, app_h, "", false});
    buttons_.push_back({kZ, a.x + a.w / 2 - small_w / 2 - 10 * dp, low, small_w, small_h, "SELECT", false});
    buttons_.push_back({kStart, a.x + a.w / 2 + small_w / 2 + 10 * dp, low, small_w, small_h, "START", false});
    message_y_ = a.y + top_band;
  }
  pad_r_ = r;
  // A and B as on a GBA: A up and to the right of B, tilted as a thumb rests.
  const float face = std::min(68 * dp * k, r * 0.95f);
  buttons_.push_back({kA, fx + r * 0.47f, fy - r * 0.30f, face, face, "A", true});
  buttons_.push_back({kB, fx - r * 0.47f, fy + r * 0.30f, face, face, "B", true});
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
  const float x = e.tfinger.x * static_cast<float>(setup_.width), y = e.tfinger.y * static_cast<float>(setup_.height);
  if (e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_CANCELED) return fingers_.erase(e.tfinger.fingerID) > 0;
  uint32_t before = buttons();
  for (const auto& [id, b] : fingers_) before |= b & kAppBits;
  if (e.type == SDL_EVENT_FINGER_DOWN) {
    if (!hits(x, y)) return false;  // a touch elsewhere (the picture) isn't ours
    fingers_[e.tfinger.fingerID] = at(x, y);
  } else {
    // Motion: a finger that started on a control follows to whatever it is on now. The app's own
    // buttons are taps: sliding onto them doesn't press them.
    auto it = fingers_.find(e.tfinger.fingerID);
    if (it == fingers_.end()) return false;
    it->second = (at(x, y) & ~kAppBits) | (it->second & kAppBits);
  }
  uint32_t now = buttons();
  for (const auto& [id, b] : fingers_) now |= b & kAppBits;
  presses_ |= now & ~before;
  return true;
}

void TouchControls::release_all() { fingers_.clear(); }

std::vector<TouchControls::Placed> TouchControls::placed() const {
  std::vector<Placed> out;
  for (const Button& b : buttons_) out.push_back({b.bit, b.x, b.y, b.w, b.h});
  return out;
}

uint32_t TouchControls::buttons() const {
  uint32_t bits = 0;
  for (const auto& [id, b] : fingers_) bits |= b;
  return bits & ~kAppBits;
}

uint32_t TouchControls::take_presses() {
  const uint32_t p = presses_;
  presses_ = 0;
  return p;
}

void TouchControls::draw(Ui& ui, float opacity) const {
  uint32_t held = buttons();
  for (const auto& [id, b] : fingers_) held |= b & kAppBits;
  const float o = std::clamp(opacity, 0.15f, 1.0f);
  const Color base = rgb(0xFFFFFF, 0.16f * o), pressed = rgb(0xFFFFFF, 0.40f * o), edge = rgb(0xFFFFFF, 0.42f * o),
              label = rgb(0xFFFFFF, 0.85f * o), ring = rgb(0xFFFFFF, 0.06f * o);
  const float dp = setup_.density;
  // The D-pad: a cross of two bars in a faint circle; the pressed arms lit.
  const float r = pad_r_, arm = r * 0.62f, thick = r * 0.6f;
  ui.rect(pad_x_ - r, pad_y_ - r, 2 * r, 2 * r, ring, r);
  auto arm_rect = [&](float x, float y, float w, float h, int bit) {
    ui.rect(x, y, w, h, (held & (1u << bit)) ? pressed : base, thick * 0.25f);
  };
  arm_rect(pad_x_ - thick / 2, pad_y_ - r * 0.95f, thick, arm, kDUp);
  arm_rect(pad_x_ - thick / 2, pad_y_ + r * 0.95f - arm, thick, arm, kDDown);
  arm_rect(pad_x_ - r * 0.95f, pad_y_ - thick / 2, arm, thick, kDLeft);
  arm_rect(pad_x_ + r * 0.95f - arm, pad_y_ - thick / 2, arm, thick, kDRight);
  ui.rect(pad_x_ - thick / 2, pad_y_ - thick / 2, thick, thick, base, 0);
  for (const Button& b : buttons_) {
    const bool on = (held & (1u << b.bit)) != 0 || (b.bit == kFastBit && fast_on_);
    const float radius = b.round ? b.w / 2 : b.h / 2;
    const float x0 = b.x - b.w / 2, y0 = b.y - b.h / 2;
    ui.rect(x0, y0, b.w, b.h, on ? (b.bit == kFastBit ? rgb(0xE8262E, 0.55f * o) : pressed) : base, radius);
    ui.outline(x0, y0, b.w, b.h, edge, radius, std::max(1.5f, 1.2f * dp));
    if (b.bit == kMenuBit) {
      // Three bars: the menu.
      const float bw = b.h * 0.5f, bh = std::max(2.0f, b.h * 0.07f);
      for (int i = -1; i <= 1; ++i) ui.rect(b.x - bw / 2, b.y + static_cast<float>(i) * b.h * 0.17f - bh / 2, bw, bh, label, bh / 2);
    } else if (b.bit == kFastBit) {
      ui.text(b.x, b.y - b.h * 0.36f, "\xC2\xBB", b.h * 0.6f, label, true, Align::Center);  // »
    } else {
      const float size = b.round ? b.h * 0.42f : b.h * 0.40f;
      ui.text(b.x, b.y - size * 0.62f, b.label, size, label, true, Align::Center);
    }
  }
}

}  // namespace p64
