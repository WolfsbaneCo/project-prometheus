// The phone interface: the Android app's own layouts (app.hpp, "The phone interface"). Android
// emulators were the reference (Lemuroid above all): a library of big tiles with the last game to
// carry on at the top and a bar of the app's places at the bottom; the game with its controls under
// the thumbs, upright with the picture at the top; menus as full-screen lists with large rows, one
// thing per row, a back arrow at the top, everything a tap.
//
// Sizes are in dp: a row is 56 dp tall, body text 16 sp, as Android's own apps. The computer app
// keeps its layouts (they suit a monitor at arm's length); both share the menus' contents and
// actions, so a setting means the same in both.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>

#include "app.hpp"
#include "app_shared.hpp"
#include "handheld_save.hpp"
#include "resume.hpp"
#ifdef __ANDROID__
#include "android.hpp"
#endif

namespace p64 {
namespace fs = std::filesystem;

namespace {

constexpr int kPhoneSettingsRow = 5000;  // the in-game menu's row for the Settings page
// The Settings page's rows.
enum { kSetSize = 1, kSetOpacity, kSetVibrate, kSetOrientation, kSetControllers, kSetHelp, kSetBackup, kSetOnline };
// The library's places (bottom bar) and tiles.
enum { kNavOnline = 1, kNavBackup, kNavSettings, kNavAdd };

const char* const kSizeNames[] = {"Small", "Normal", "Large", "Extra large"};
const float kSizeScale[] = {0.85f, 1.0f, 1.15f, 1.3f};
const char* const kOpacityNames[] = {"Faint", "Medium", "Solid"};
const float kOpacity[] = {0.55f, 0.8f, 1.0f};
const char* const kOrientationNames[] = {"Turns with the phone", "Always sideways", "Always upright"};

Color console_colour(System s) {
  switch (s) {
    case System::GBA: return rgb(0x7B61E8);
    case System::GB: return rgb(0x2FB45A);
    case System::PSP: return rgb(0x3D7BF0);
    default: return rgb(0xE8262E);
  }
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// Metrics

void App::update_phone_metrics() {
  if (!phone_ui_) return;
#ifdef __ANDROID__
  const float scale = SDL_GetWindowDisplayScale(window_);
  density_ = scale > 0.5f ? scale : 2.0f;
#else
  const char* d = SDL_getenv("P64_DENSITY");
  density_ = d ? std::max(0.5f, static_cast<float>(std::atof(d))) : 2.75f;
#endif
  safe_ = {0, 0, static_cast<float>(out_w_), static_cast<float>(out_h_)};
  SDL_Rect r{};
  int ww = 0, wh = 0;
  SDL_GetWindowSize(window_, &ww, &wh);
  if (SDL_GetWindowSafeArea(window_, &r) && ww > 0 && wh > 0 && r.w > 0 && r.h > 0) {
    const float kx = static_cast<float>(out_w_) / static_cast<float>(ww), ky = static_cast<float>(out_h_) / static_cast<float>(wh);
    safe_ = {r.x * kx, r.y * ky, r.w * kx, r.h * ky};
  }
}

TouchControls::Area App::game_area() const {
  const float W = static_cast<float>(out_w_), H = static_cast<float>(out_h_);
  if (!upright()) return {0, 0, W, H};
  // Upright: the picture at the top, as wide as the screen; the controls get the rest.
  float aspect = core_.av().geometry.aspect_ratio;
  if (aspect <= 0 && core_.av().geometry.base_height > 0) {
    aspect = static_cast<float>(core_.av().geometry.base_width) / static_cast<float>(core_.av().geometry.base_height);
  }
  if (aspect <= 0) aspect = 1.5f;
  const float top = safe_.y;
  const float h = std::min(W / aspect, (H - top) * 0.6f);
  return {0, top, W, h};
}

float App::touch_scale() const { return kSizeScale[std::clamp(settings_.get_int("touch_size", 1), 0, 3)]; }
float App::touch_opacity() const { return kOpacity[std::clamp(settings_.get_int("touch_opacity", 1), 0, 2)]; }

void App::apply_orientation() {
#ifdef __ANDROID__
  // SDL asks Android for an orientation again whenever the window changes, from its hint: the hint
  // says the same, so the player's choice holds.
  static const char* const kAllowed[] = {"LandscapeLeft LandscapeRight Portrait PortraitUpsideDown", "LandscapeLeft LandscapeRight",
                                         "Portrait PortraitUpsideDown"};
  const int mode = std::clamp(settings_.get_int("orientation", 0), 0, 2);
  SDL_SetHint(SDL_HINT_ORIENTATIONS, kAllowed[mode]);
  android::set_orientation(mode);
#endif
}

void App::open_settings() {
  settings_return_ = overlay_ == Overlay::Menu ? Overlay::Menu : Overlay::None;
  overlay_ = Overlay::Settings;
}

// ---------------------------------------------------------------------------------------------
// A page: a bar at the top (back, title) and a column of rows that scrolls

void App::phone_page(PhoneCtx ctx, const std::string& title, const std::string& subtitle, std::vector<PhoneRow> rows,
                     bool close_icon) {
  const float W = static_cast<float>(out_w_), H = static_cast<float>(out_h_);
  const std::string key = std::to_string(static_cast<int>(ctx)) + "|" + title;
  if (key != phone_page_key_) {
    phone_page_key_ = key;
    phone_scroll_ = 0;
  }
  phone_ctx_ = ctx;
  ui_.rect(0, 0, W, H, screen_ == Screen::Playing ? rgb(0x0A0A0B) : kBg1);
  add_hit(0, 0, W, H, kHitPanel);
  const float bar_top = safe_.y, bar_h = dp(subtitle.empty() ? 56 : 64);
  const float cw = std::min(safe_.w - dp(32), dp(640)), cx = safe_.x + (safe_.w - cw) / 2;
  const float view_top = bar_top + bar_h, view_bottom = safe_.y + safe_.h;
  float y = view_top + dp(8) - phone_scroll_;
  const float gap = dp(8);
  const auto visible = [&](float top, float h) { return top + h > view_top && top < view_bottom; };
  for (std::size_t i = 0; i < rows.size(); ++i) {
    PhoneRow& r = rows[i];
    const int base = static_cast<int>(i) * 4;
    const Color label_c = r.enabled ? kText : kFaint, value_c = r.enabled ? kDim : kFaint;
    switch (r.kind) {
      case PhoneRow::Header: {
        const float h = dp(r.label.empty() ? 8 : 40);
        if (!r.label.empty() && visible(y, h)) ui_.text(cx + dp(4), y + dp(16), r.label, dp(13), kRed, true);
        y += h;
        continue;
      }
      case PhoneRow::Note: {
        const auto lines = wrap(ui_, r.label, dp(14), cw - dp(8), false, 12);
        const float h = dp(20) * static_cast<float>(lines.size()) + dp(6);
        if (visible(y, h)) {
          float ly = y;
          for (const auto& line : lines) {
            ui_.text(cx + dp(4), ly, line, dp(14), r.accent ? rgb(0xF2C12E) : kDim);
            ly += dp(20);
          }
        }
        y += h + gap;
        continue;
      }
      case PhoneRow::Custom: {
        const float h = dp(r.height);
        if (visible(y, h) && r.draw) r.draw(cx, y, cw);
        y += h + gap;
        continue;
      }
      case PhoneRow::Field: {
        const float h = dp(76);
        if (visible(y, h)) {
          ui_.text(cx + dp(4), y, r.label, dp(13), kDim);
          const bool focused = static_cast<int>(text_field_) == r.field;
          ui_.rect(cx, y + dp(22), cw, dp(50), kTile, dp(12));
          ui_.outline(cx, y + dp(22), cw, dp(50), focused ? kRed : rgb(0xFFFFFF, 0.12f), dp(12), focused ? dp(2) : dp(1));
          std::string text = r.on ? std::string(std::min<std::size_t>(r.value.size(), 40), '*') : r.value;
          if (text.empty() && !focused) {
            ui_.text(cx + dp(16), y + dp(36), ui_.fit(r.hint, dp(16), cw - dp(32)), dp(16), kFaint);
          } else {
            if (focused && (SDL_GetTicks() / 500) % 2 == 0) text += "|";
            ui_.text(cx + dp(16), y + dp(36), ui_.fit(text, dp(16), cw - dp(32)), dp(16), kText);
          }
          add_hit(cx, y + dp(22), cw, dp(50), kHitPhone, base);
        }
        y += h + gap;
        continue;
      }
      case PhoneRow::Button: {
        const float h = dp(52);
        if (visible(y, h)) {
          const Color fill = !r.enabled ? rgb(0xFFFFFF, 0.05f) : r.accent ? kRed : rgb(0xFFFFFF, 0.10f);
          ui_.rect(cx, y, cw, h, fill, dp(14));
          ui_.text(cx + cw / 2, y + dp(15), r.label, dp(16), r.enabled ? kText : kFaint, true, Align::Center);
          if (r.enabled) add_hit(cx, y, cw, h, kHitPhone, base);
        }
        y += h + gap;
        continue;
      }
      default:
        break;
    }
    // Action, Choice, Toggle: a card 56 dp tall (64 with a second line).
    const bool two_lines = r.kind == PhoneRow::Action && !r.value.empty() && !r.chevron &&
                           ui_.measure(r.label, dp(16), true) + ui_.measure(r.value, dp(14)) > cw - dp(48);
    const float h = dp(two_lines ? 68 : 56);
    if (visible(y, h)) {
      ui_.rect(cx, y, cw, h, kTile, dp(14));
      if (r.kind == PhoneRow::Choice) {
        // < value >: the arrows change it, a tap on the row does the row's own thing.
        const float bw = dp(44), vw = std::max(dp(96), ui_.measure(r.value, dp(14), true) + dp(16));
        const float right = cx + cw - dp(6);
        ui_.text(cx + dp(16), y + dp(17), ui_.fit(r.label, dp(16), cw - 2 * bw - vw - dp(28), true), dp(16), label_c, true);
        ui_.rect(right - bw, y + dp(6), bw, dp(44), rgb(0xFFFFFF, 0.07f), dp(10));
        ui_.text(right - bw / 2, y + dp(15), ">", dp(18), label_c, true, Align::Center);
        ui_.text(right - bw - vw / 2, y + dp(19), ui_.fit(r.value, dp(14), vw), dp(14), kText, true, Align::Center);
        ui_.rect(right - 2 * bw - vw, y + dp(6), bw, dp(44), rgb(0xFFFFFF, 0.07f), dp(10));
        ui_.text(right - 1.5f * bw - vw, y + dp(15), "<", dp(18), label_c, true, Align::Center);
        if (r.enabled) {
          add_hit(cx, y, cw - 2 * bw - vw - dp(6), h, kHitPhone, base);
          add_hit(right - 2 * bw - vw, y, bw, h, kHitPhone, base + 1);
          add_hit(right - bw, y, bw, h, kHitPhone, base + 2);
          add_hit(right - bw - vw, y, vw, h, kHitPhone, base + 2);  // the value: the next one
        }
      } else if (r.kind == PhoneRow::Toggle) {
        ui_.text(cx + dp(16), y + dp(17), ui_.fit(r.label, dp(16), cw - dp(90), true), dp(16), label_c, true);
        const float tw = dp(48), th = dp(28), tx = cx + cw - dp(16) - tw, ty = y + (h - th) / 2;
        ui_.rect(tx, ty, tw, th, r.on ? kRed : rgb(0xFFFFFF, 0.16f), th / 2);
        ui_.rect(r.on ? tx + tw - th + dp(3) : tx + dp(3), ty + dp(3), th - dp(6), th - dp(6), kText, (th - dp(6)) / 2);
        if (r.enabled) add_hit(cx, y, cw, h, kHitPhone, base);
      } else {
        const float right = cx + cw - dp(16);
        float value_right = right;
        if (r.chevron) {
          ui_.text(right, y + dp(16), ">", dp(18), kFaint, true, Align::Right);
          value_right -= dp(22);
        }
        if (two_lines) {
          ui_.text(cx + dp(16), y + dp(12), ui_.fit(r.label, dp(16), cw - dp(40), true), dp(16), label_c, true);
          ui_.text(cx + dp(16), y + dp(38), ui_.fit(r.value, dp(14), cw - dp(40)), dp(14), value_c);
        } else {
          const float vw = r.value.empty() ? 0 : std::min(ui_.measure(r.value, dp(14)), cw * 0.5f);
          ui_.text(cx + dp(16), y + dp(17), ui_.fit(r.label, dp(16), value_right - cx - dp(32) - vw, true), dp(16), label_c, true);
          if (!r.value.empty()) ui_.text(value_right, y + dp(19), ui_.fit(r.value, dp(14), cw * 0.5f), dp(14), value_c, false, Align::Right);
        }
        if (r.enabled) add_hit(cx, y, cw, h, kHitPhone, base);
      }
    }
    y += h + gap;
  }
  const float content = y + phone_scroll_ - view_top + dp(24);
  phone_scroll_max_ = std::max(0.0f, content - (view_bottom - view_top));
  phone_scroll_ = std::clamp(phone_scroll_, 0.0f, phone_scroll_max_);

  // The bar at the top, over the rows that scroll under it.
  ui_.rect(0, 0, W, bar_top + bar_h, screen_ == Screen::Playing ? rgb(0x0E0E10) : kBg1);
  ui_.rect(0, bar_top + bar_h - dp(1), W, dp(1), rgb(0xFFFFFF, 0.06f));
  add_hit(0, 0, W, bar_top + bar_h, kHitPanel);
  const float bx = safe_.x + dp(4);
  ui_.text(bx + dp(24), bar_top + (bar_h - dp(28)) / 2 - dp(2), close_icon ? "x" : "<", dp(24), kText, true, Align::Center);
  add_hit(safe_.x, bar_top, dp(56), bar_h, kHitPhoneBack);
  const float tx = bx + dp(56);
  if (subtitle.empty()) {
    ui_.text(tx, bar_top + dp(15), ui_.fit(title, dp(20), safe_.x + safe_.w - tx - dp(16), true), dp(20), kText, true);
  } else {
    ui_.text(tx, bar_top + dp(10), ui_.fit(title, dp(19), safe_.x + safe_.w - tx - dp(16), true), dp(19), kText, true);
    ui_.text(tx, bar_top + dp(36), ui_.fit(subtitle, dp(13), safe_.x + safe_.w - tx - dp(16)), dp(13), kDim);
  }
  phone_rows_ = std::move(rows);
}

void App::phone_back() {
  if (text_field_ != TextField::None) {
    focus_field(TextField::None);
    return;
  }
  ui_action(kBack);
}

void App::phone_activate(std::size_t index, int dir) {
  if (index >= phone_rows_.size()) return;
  const PhoneRow r = phone_rows_[index];
  if (r.kind == PhoneRow::Field) {
    focus_field(static_cast<TextField>(r.field));
    return;
  }
  if (text_field_ != TextField::None) focus_field(TextField::None);
  switch (phone_ctx_) {
    case PhoneCtx::Menu:
      if (r.id == kPhoneSettingsRow) {
        open_settings();
      } else {
        menu_change(r.id, dir);
      }
      break;
    case PhoneCtx::Online: online_click(dir < 0 && r.id_dec >= 0 ? r.id_dec : dir > 0 && r.id_inc >= 0 ? r.id_inc : r.id); break;
    case PhoneCtx::Backup: backup_click(r.id); break;
    case PhoneCtx::Settings: {
      const int step = dir == 0 ? 1 : dir;
      switch (r.id) {
        case kSetSize: settings_.set_int("touch_size", (std::clamp(settings_.get_int("touch_size", 1), 0, 3) + step + 4) % 4); break;
        case kSetOpacity:
          settings_.set_int("touch_opacity", (std::clamp(settings_.get_int("touch_opacity", 1), 0, 2) + step + 3) % 3);
          break;
        case kSetVibrate: settings_.set_int("touch_vibrate", settings_.get_int("touch_vibrate", 1) ? 0 : 1); break;
        case kSetOrientation:
          settings_.set_int("orientation", (std::clamp(settings_.get_int("orientation", 0), 0, 2) + step + 3) % 3);
          apply_orientation();
          break;
        case kSetControllers: open_controls(); break;
        case kSetHelp: overlay_ = Overlay::Help; break;
        case kSetBackup: open_backup(); break;
        case kSetOnline: open_online(); break;
        default: break;
      }
      settings_.save();
      break;
    }
    case PhoneCtx::Help: break;
  }
}

// A tap acts when the finger lifts without having moved (a move scrolls instead), as Android lists do.
void App::handle_phone_pointer(const SDL_Event& e) {
  const float d = SDL_GetWindowPixelDensity(window_) > 0 ? SDL_GetWindowPixelDensity(window_) : 1.0f;
  if (e.type == SDL_EVENT_MOUSE_WHEEL) {
    phone_scroll_ = std::clamp(phone_scroll_ - e.wheel.y * dp(48), 0.0f, phone_scroll_max_);
    return;
  }
  if (e.type == SDL_EVENT_MOUSE_MOTION) {
    mouse_x_ = e.motion.x * d;
    mouse_y_ = e.motion.y * d;
    if (phone_pressed_) {
      const float dy = mouse_y_ - press_y_;
      if (!phone_dragged_ && (std::abs(dy) > dp(10) || std::abs(mouse_x_ - press_x_) > dp(10))) phone_dragged_ = true;
      if (phone_dragged_) phone_scroll_ = std::clamp(press_scroll_ - dy, 0.0f, phone_scroll_max_);
    }
    return;
  }
  if (e.type != SDL_EVENT_MOUSE_BUTTON_DOWN && e.type != SDL_EVENT_MOUSE_BUTTON_UP) return;
  mouse_x_ = e.button.x * d;
  mouse_y_ = e.button.y * d;
  if (e.button.button != SDL_BUTTON_LEFT) {
    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) ui_action(overlay_ != Overlay::None ? kBack : kMenu);
    return;
  }
  if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
    phone_pressed_ = true;
    phone_dragged_ = false;
    press_x_ = mouse_x_;
    press_y_ = mouse_y_;
    press_scroll_ = phone_scroll_;
    return;
  }
  const bool tap = phone_pressed_ && !phone_dragged_;
  phone_pressed_ = false;
  if (!tap) return;
  if (const Hit* h = hit_at(press_x_, press_y_)) {
    const Hit hit = *h;
    click(hit, 1);
  }
}

// ---------------------------------------------------------------------------------------------
// The library

// The bottom bar's icons, drawn from shapes (about 20 dp, centred on cx, cy): the games (a grid), play
// online (two linked rings), back up (a cloud), settings (sliders).
void App::nav_icon(int which, float cx, float cy, Color c) {
  const float u = dp(1);
  switch (which) {
    case 0:
      for (int i = 0; i < 4; ++i) {
        const float x = cx - 9 * u + static_cast<float>(i % 2) * 10 * u, y = cy - 9 * u + static_cast<float>(i / 2) * 10 * u;
        ui_.rect(x, y, 8 * u, 8 * u, c, 2 * u);
      }
      break;
    case 1:
      ui_.outline(cx - 11 * u, cy - 5 * u, 13 * u, 10 * u, c, 5 * u, 2 * u);
      ui_.outline(cx - 2 * u, cy - 5 * u, 13 * u, 10 * u, c, 5 * u, 2 * u);
      break;
    case 2:
      ui_.rect(cx - 10 * u, cy - 1 * u, 20 * u, 8 * u, c, 4 * u);
      ui_.rect(cx - 7 * u, cy - 5 * u, 9 * u, 9 * u, c, 4.5f * u);
      ui_.rect(cx - 2 * u, cy - 8 * u, 10 * u, 10 * u, c, 5 * u);
      break;
    default:
      for (int i = 0; i < 3; ++i) {
        const float y = cy - 7 * u + static_cast<float>(i) * 7 * u, knob = cx + (i == 1 ? 3.0f : -4.0f) * u;
        ui_.rect(cx - 10 * u, y - 1 * u, 20 * u, 2 * u, c, 1 * u);
        ui_.rect(knob - 3 * u, y - 3 * u, 6 * u, 6 * u, c, 3 * u);
      }
      break;
  }
}

void App::draw_phone_home() {
  const float W = static_cast<float>(out_w_), H = static_cast<float>(out_h_);
  if (phone_page_key_ != "home") {
    phone_page_key_ = "home";
    phone_scroll_ = 0;
  }
  ui_.gradient(0, 0, W, H, kBg0, kBg1);
  const float nav_h = dp(64), bar_h = dp(64);
  const float top = safe_.y, bottom = safe_.y + safe_.h;
  const float cw = std::min(safe_.w - dp(32), dp(1000)), cx = safe_.x + (safe_.w - cw) / 2;
  const float view_top = top + bar_h, view_bottom = bottom - nav_h;
  float y = view_top + dp(4) - phone_scroll_;

  // Which games have somewhere to carry on from (a resume point): looked up now and then, not per frame.
  static uint64_t checked_ns = 0;
  static std::vector<bool> resumable;
  if (SDL_GetTicksNS() - checked_ns > 3'000'000'000ull || resumable.size() != games_.size()) {
    checked_ns = SDL_GetTicksNS();
    resumable.assign(games_.size(), false);
    for (std::size_t i = 0; i < games_.size(); ++i) {
      if (!handheld::is_handheld(games_[i].system)) continue;
      resume::Point p;
      resumable[i] = resume::read(resume::dir(library_for(games_[i].system), games_[i].internal_name), p);
    }
  }

  if (games_.empty()) {
    // Nothing yet: what to do, and the button to do it.
    const float mid = (view_top + view_bottom) / 2;
    ui_.image(ui_.logo(), W / 2 - dp(36), mid - dp(140), dp(72), dp(72));
    ui_.text(W / 2, mid - dp(52), "Add your games", dp(22), kText, true, Align::Center);
    float ly = mid - dp(16);
    for (const auto& line : wrap(ui_, "Pick your GBA and Game Boy games (.gba, .gb, .gbc, or in a .zip). They are copied into "
                                      "the app, so you can pick them from anywhere: Downloads, Drive, a memory card.",
                                 dp(14), std::min(cw, dp(420)), false, 4)) {
      ui_.text(W / 2, ly, line, dp(14), kDim, false, Align::Center);
      ly += dp(20);
    }
    const float bw = dp(200);
    ui_.rect(W / 2 - bw / 2, ly + dp(16), bw, dp(52), kRed, dp(26));
    ui_.text(W / 2, ly + dp(31), "Add games", dp(16), kText, true, Align::Center);
    add_hit(W / 2 - bw / 2, ly + dp(16), bw, dp(52), kHitPhoneNav, kNavAdd);
  } else {
    // The last game played, to carry on: the first thing on the screen.
    const std::string last = settings_.get("last_game");
    int last_i = -1;
    for (std::size_t i = 0; i < games_.size(); ++i) {
      if (utf8(games_[i].path) == last) last_i = static_cast<int>(i);
    }
    if (last_i >= 0) {
      const Game& g = games_[static_cast<std::size_t>(last_i)];
      const float h = dp(96);
      ui_.text(cx + dp(4), y + dp(8), "Continue playing", dp(13), kRed, true);
      y += dp(32);
      ui_.rect(cx, y, cw, h, rgb(0x2A1A1A), dp(18));
      ui_.rect(cx, y, dp(6), h, console_colour(g.system), dp(3));
      ui_.text(cx + dp(22), y + dp(18), ui_.fit(g.title, dp(19), cw - dp(150), true), dp(19), kText, true);
      ui_.text(cx + dp(22), y + dp(52),
               std::string(system_name(g.system)) + "  \xC2\xB7  " +
                   (resumable.size() > static_cast<std::size_t>(last_i) && resumable[static_cast<std::size_t>(last_i)]
                        ? "carries on where you stopped"
                        : "starts from your save"),
               dp(14), kDim);
      ui_.rect(cx + cw - dp(104), y + dp(26), dp(88), dp(44), kRed, dp(22));
      ui_.text(cx + cw - dp(60), y + dp(38), "Play", dp(16), kText, true, Align::Center);
      add_hit(cx, y, cw, h, kHitPhoneTile, last_i);
      y += h + dp(20);
    }
    ui_.text(cx + dp(4), y + dp(8), "Your games  (" + std::to_string(games_.size()) + ")", dp(13), kRed, true);
    y += dp(32);
    const float min_w = dp(156), gap = dp(12);
    const int cols = std::max(2, static_cast<int>((cw + gap) / (min_w + gap)));
    const float tw = (cw - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols), th = dp(112);
    for (std::size_t i = 0; i < games_.size(); ++i) {
      const int col = static_cast<int>(i) % cols, row = static_cast<int>(i) / cols;
      const float tx = cx + static_cast<float>(col) * (tw + gap), ty = y + static_cast<float>(row) * (th + gap);
      if (ty + th < view_top || ty > view_bottom) continue;
      const Game& g = games_[i];
      ui_.rect(tx, ty, tw, th, kTile, dp(16));
      // The console, as a coloured label; a dot when it carries on where it stopped.
      const std::string sys = system_name(g.system);
      const float lw = ui_.measure(sys, dp(11), true) + dp(14);
      ui_.rect(tx + dp(12), ty + dp(12), lw, dp(20), console_colour(g.system), dp(10));
      ui_.text(tx + dp(12) + lw / 2, ty + dp(14), sys, dp(11), kText, true, Align::Center);
      if (i < resumable.size() && resumable[i]) {
        ui_.text(tx + tw - dp(12), ty + dp(14), "Resume", dp(11), kRed, true, Align::Right);
      }
      float ly = ty + th - dp(12) - dp(40);
      const auto lines = wrap(ui_, g.title, dp(15), tw - dp(24), true, 2);
      if (lines.size() == 1) ly += dp(20);
      for (const auto& line : lines) {
        ui_.text(tx + dp(12), ly, line, dp(15), kText, true);
        ly += dp(20);
      }
      add_hit(tx, ty, tw, th, kHitPhoneTile, static_cast<int>(i));
    }
    const int rows = (static_cast<int>(games_.size()) + cols - 1) / cols;
    y += static_cast<float>(rows) * (th + gap) + dp(home_bar_add() ? 16 : 84);  // room for the Add button
    phone_scroll_max_ = std::max(0.0f, y + phone_scroll_ - view_bottom);
    phone_scroll_ = std::clamp(phone_scroll_, 0.0f, phone_scroll_max_);

    if (!home_bar_add()) {
      // Add games: a button floating above the bar (upright; sideways it is in the top bar, as a
      // floating one would sit on the short row of games).
      const float fw = dp(150), fh = dp(52), fx = safe_.x + safe_.w - dp(16) - fw, fy = view_bottom - dp(16) - fh;
      ui_.rect(fx, fy + dp(3), fw, fh, rgb(0x000000, 0.35f), fh / 2);
      ui_.rect(fx, fy, fw, fh, kRed, fh / 2);
      ui_.text(fx + fw / 2, fy + dp(15), "+  Add games", dp(16), kText, true, Align::Center);
      add_hit(fx, fy, fw, fh, kHitPhoneNav, kNavAdd);
    }
  }

  // The bar at the top: the app's name, and the backup's state.
  ui_.rect(0, 0, W, top + bar_h, kBg0);
  ui_.image(ui_.logo_small(), safe_.x + dp(16), top + dp(14), dp(36), dp(36));
  ui_.text(safe_.x + dp(62), top + dp(19), "Project Prometheus", dp(20), kText, true);
  add_hit(0, 0, W, top + bar_h, kHitPanel);
  float status_right = safe_.x + safe_.w - dp(16);
  if (home_bar_add()) {
    const float bw = dp(140), bh = dp(40), bx = safe_.x + safe_.w - dp(16) - bw, by = top + (bar_h - bh) / 2;
    ui_.rect(bx, by, bw, bh, kRed, bh / 2);
    ui_.text(bx + bw / 2, by + dp(10), "+  Add games", dp(15), kText, true, Align::Center);
    add_hit(bx, by, bw, bh, kHitPhoneNav, kNavAdd);
    status_right = bx - dp(16);
  }
  if (backup_.connected()) {
    const std::string b = backup_.state() == Backup::State::Working ? "Backing up..." : backup_.problem().empty() ? "Backed up" : "Backup needs you";
    ui_.text(status_right, top + dp(23), b, dp(13), backup_.problem().empty() ? kDim : rgb(0xF2C12E), false, Align::Right);
  }

  // The bar at the bottom: the app's places, each a big target.
  const float ny = bottom - nav_h;
  ui_.rect(0, ny, W, H - ny, rgb(0x111113));
  ui_.rect(0, ny, W, dp(1), rgb(0xFFFFFF, 0.06f));
  struct Item {
    const char* label;
    int id;
  };
  const Item items[] = {{"Games", 0}, {"Play online", kNavOnline}, {"Back up", kNavBackup}, {"Settings", kNavSettings}};
  const float iw = safe_.w / 4;
  for (int i = 0; i < 4; ++i) {
    const float ix = safe_.x + iw * static_cast<float>(i);
    const bool active = i == 0;
    if (active) ui_.rect(ix + iw / 2 - dp(28), ny + dp(9), dp(56), dp(28), rgb(0xE8262E, 0.22f), dp(14));
    nav_icon(i, ix + iw / 2, ny + dp(23), active ? kRed : kDim);
    ui_.text(ix + iw / 2, ny + dp(40), items[i].label, dp(12), active ? kText : kDim, active, Align::Center);
    add_hit(ix, ny, iw, nav_h, kHitPhoneNav, items[i].id);
  }
}

// ---------------------------------------------------------------------------------------------
// The in-game menu

void App::draw_phone_menu() {
  const auto items = menu_items();
  std::vector<PhoneRow> rows;
  std::string title = game_ ? game_->title : "Menu";
  std::string subtitle = "Paused";
  if (picking_second_) {
    title = "Link play";
    subtitle = "Trade and battle: online, or with another of your games here";
  } else if (menu_page_ == MenuPage::Picture) {
    title = "Picture & sound";
  } else if (menu_page_ == MenuPage::Pokemon) {
    title = "Game extras";
  }
  const bool main_page = menu_page_ == MenuPage::Main && !picking_second_;
  const auto header_for = [](int id) -> std::string {
    switch (id) {
      case kSaveState: return "Save states";
      case kPictureGroup: return "Settings";
      case kLocalLinkItem: case kLocalFocusItem: case kPokemonGroup: return "Play";
      case kReset: return "Game";
      default: return {};
    }
  };
  bool settings_added = false;
  for (const auto& it : items) {
    // What a phone has no use for: the window, keyboard seats, and Back (the arrow at the top).
    if (it.id == kFullscreenItem || it.id == kBackItem || it.id == kPickBack) continue;
    if (it.id == kPlayers && input_.seated_count() <= 1) continue;
    if (it.id == kControlsItem) continue;  // controllers: on the Settings page
    if (it.id == kResume) {
      PhoneRow r;
      r.kind = PhoneRow::Button;
      r.label = "Resume";
      r.id = kResume;
      r.accent = true;
      rows.push_back(r);
      continue;
    }
    if (main_page && it.group) {
      const std::string h = header_for(it.id);
      PhoneRow hr;
      hr.kind = PhoneRow::Header;
      hr.label = h;
      rows.push_back(hr);
    }
    PhoneRow r;
    r.id = it.id;
    r.label = it.label;
    r.value = it.value;
    if (r.value.size() >= 3 && r.value.compare(r.value.size() - 3, 3, "  >") == 0) {
      r.value.resize(r.value.size() - 3);
      r.chevron = true;
    }
    r.kind = menu_adjustable(it.id) ? PhoneRow::Choice : PhoneRow::Action;
    if (it.id == kSaveState || it.id == kLoadState) r.value = "Slot " + std::to_string(slot_);
    if (it.id == kQuit) r.label = "Quit to library";
    rows.push_back(r);
    if (main_page && it.id == kPictureGroup && !settings_added) {
      settings_added = true;
      PhoneRow sr;
      sr.id = kPhoneSettingsRow;
      sr.label = "Touch controls & screen";
      sr.value = kSizeNames[std::clamp(settings_.get_int("touch_size", 1), 0, 3)];
      sr.chevron = true;
      rows.push_back(sr);
    }
  }
  if (main_page && !settings_added) {
    PhoneRow sr;
    sr.id = kPhoneSettingsRow;
    sr.label = "Touch controls & screen";
    sr.chevron = true;
    rows.push_back(sr);
  }
  if (main_page) {
    PhoneRow n;
    n.kind = PhoneRow::Note;
    n.label = "Save state keeps this exact moment in the slot shown (the arrows pick the slot). Quitting keeps where you "
              "are too: the game carries on from there next time, here or on your PC.";
    rows.push_back(n);
  }
  phone_page(PhoneCtx::Menu, title, subtitle, std::move(rows), main_page);
}

// ---------------------------------------------------------------------------------------------
// Settings and help

void App::draw_phone_settings() {
  std::vector<PhoneRow> rows;
  auto header = [&](const char* t) {
    PhoneRow r;
    r.kind = PhoneRow::Header;
    r.label = t;
    rows.push_back(r);
  };
  auto choice = [&](const char* label, const std::string& value, int id) {
    PhoneRow r;
    r.kind = PhoneRow::Choice;
    r.label = label;
    r.value = value;
    r.id = id;
    rows.push_back(r);
  };
  auto action = [&](const char* label, const std::string& value, int id) {
    PhoneRow r;
    r.label = label;
    r.value = value;
    r.id = id;
    r.chevron = true;
    rows.push_back(r);
  };
  header("Touch controls");
  choice("Size", kSizeNames[std::clamp(settings_.get_int("touch_size", 1), 0, 3)], kSetSize);
  choice("Visibility", kOpacityNames[std::clamp(settings_.get_int("touch_opacity", 1), 0, 2)], kSetOpacity);
  {
    PhoneRow r;
    r.kind = PhoneRow::Toggle;
    r.label = "Vibrate on press";
    r.on = settings_.get_int("touch_vibrate", 1) != 0;
    r.id = kSetVibrate;
    rows.push_back(r);
  }
  {
    PhoneRow n;
    n.kind = PhoneRow::Note;
    n.label = "A controller (Bluetooth or USB) works too: the touch controls step aside when you use it, and come back at "
              "your next touch.";
    rows.push_back(n);
  }
  header("Screen");
  choice("Orientation", kOrientationNames[std::clamp(settings_.get_int("orientation", 0), 0, 2)], kSetOrientation);
  {
    PhoneRow n;
    n.kind = PhoneRow::Note;
    n.label = "Upright, the game is at the top and the controls below it, as on a Game Boy. Sideways, the picture is bigger and "
              "the controls sit over its sides.";
    rows.push_back(n);
  }
  header("More");
  action("Controller buttons", "", kSetControllers);
  if (screen_ == Screen::Home) {
    action("Back up to Google Drive", backup_.connected() ? "Connected" : "Off", kSetBackup);
    action("Play online", has_group_key() ? "In a group" : "", kSetOnline);
  }
  action("How to play", "", kSetHelp);
  {
    PhoneRow n;
    n.kind = PhoneRow::Note;
    n.label = std::string("Project Prometheus ") + P64_VERSION;
    rows.push_back(n);
  }
  phone_page(PhoneCtx::Settings, "Settings", "", std::move(rows));
}

void App::draw_phone_help() {
  std::vector<PhoneRow> rows;
  auto header = [&](const char* t) {
    PhoneRow r;
    r.kind = PhoneRow::Header;
    r.label = t;
    rows.push_back(r);
  };
  auto note = [&](const std::string& t) {
    PhoneRow r;
    r.kind = PhoneRow::Note;
    r.label = t;
    rows.push_back(r);
  };
  header("Playing");
  note("The D-pad rolls between its eight directions under your thumb; A and B sit as on a GBA, L and R above, Start "
       "and Select between. Use several fingers at once.");
  note("\xC2\xBB (Fast-forward) speeds the game up until you tap it again: for walking and text. It's off while linked.");
  note("The menu (the three bars, or your phone's Back) pauses the game: save states, picture and sound, link play, quit.");
  header("Your progress");
  note("The game's own saves are kept in the app's library, with a history. Quitting also keeps the exact moment you "
       "stopped at: the game carries on from there next time.");
  note("Back up to Google Drive (on the library, Back up) with the same account as on your PC: your saves and where you "
       "stopped go between the phone and the PC by themselves.");
  header("Games");
  note("Add games on the library: pick .gba, .gb and .gbc files (or zips) from anywhere on the phone or Drive. They're "
       "copied into Android/data/com.wolfsbane.prometheus/files/Games, which a computer can also reach over USB.");
  phone_page(PhoneCtx::Help, "How to play", "", std::move(rows));
}

// ---------------------------------------------------------------------------------------------
// Messages

void App::draw_phone_toasts() {
  const uint64_t now = SDL_GetTicksNS();
  while (!toasts_.empty() && toasts_.front().until_ns < now) toasts_.pop_front();
  if (toasts_.empty()) return;
  // Where they cover the least. During a game, where the touch controls leave room: upright, between
  // the app's buttons and the clusters (never over the picture); sideways, at the top between
  // Fast-forward and Menu. Elsewhere at the bottom, newest lowest, as Android shows its messages.
  const bool in_game = screen_ == Screen::Playing && overlay_ == Overlay::None;
  float max_w = std::min(safe_.w - dp(32), dp(520));
  bool down = true;
  float y = safe_.y + dp(12);
  if (in_game && touch_visible()) {
    y = touch_.message_y();
    if (!upright()) max_w = std::min(max_w, safe_.w - dp(2 * (18 + 62 + 12)));
  } else if (!in_game) {
    down = false;
    y = safe_.y + safe_.h - dp(20);
    if (screen_ == Screen::Home && overlay_ == Overlay::None) {
      y = safe_.y + safe_.h - dp(64) - dp(16);
      if (!games_.empty() && !home_bar_add()) y -= dp(52) + dp(12);  // above the floating Add button
    }
  }
  for (auto it = toasts_.rbegin(); it != toasts_.rend(); ++it) {
    const float left_ms = static_cast<float>(it->until_ns - now) / 1e6f;
    const float alpha = std::min(1.0f, left_ms / 400.0f);
    const auto lines = wrap(ui_, it->text, dp(14), max_w - dp(32), false, 3);
    float w = 0;
    for (const auto& l : lines) w = std::max(w, ui_.measure(l, dp(14)));
    w += dp(32);
    const float h = dp(20) * static_cast<float>(lines.size()) + dp(20);
    const float x = safe_.x + (safe_.w - w) / 2;
    if (!down) y -= h;
    ui_.rect(x, y, w, h, rgb(0x1E1E22, 0.94f * alpha), dp(14));
    float ly = y + dp(10);
    for (const auto& l : lines) {
      ui_.text(x + w / 2, ly, l, dp(14), kText.with_alpha(alpha), false, Align::Center);
      ly += dp(20);
    }
    y += down ? h + dp(8) : -dp(8);
  }
}

}  // namespace p64
