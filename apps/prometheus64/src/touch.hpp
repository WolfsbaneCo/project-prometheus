// On-screen controls for a touch screen (the Android app; on a computer with P64_PHONE=1, where the
// mouse stands in for a finger). Laid out as Android emulators do (Lemuroid's controls were the
// reference): two clusters under the thumbs, the D-pad on the left and A/B on the right, each with
// its secondary buttons around it (L and Select by the D-pad, R and Start by A/B), plus Menu and
// Fast-forward. Sizes are in dp (Android's density-independent pixels), so a button is the same
// size under the thumb on any phone; the player can make them smaller or larger.
//
// - Held sideways, the clusters sit in the bottom corners over the sides of the picture,
//   see-through. Upright, the picture is at the top and the controls have the space below it to
//   themselves, as on a Game Boy, low down where the thumbs rest.
// - Several fingers at once; the D-pad takes eight directions from the angle of the thumb (with a
//   small dead centre), so a thumb rolls between them; a finger that slides from one button onto
//   another moves the press, as on a handheld.
//
// They press the same buttons a controller does (the N64-style buttons the rest of the app maps to
// each console, input.hpp), for player 1. Menu and Fast-forward are the app's own.
#pragma once

#include <SDL3/SDL_events.h>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace p64 {

class Ui;

class TouchControls {
 public:
  // The app's own buttons, beside the console's (bits above input.hpp's N64Button ones).
  static constexpr int kMenuBit = 30, kFastBit = 29;
  static constexpr uint32_t kAppBits = (1u << kMenuBit) | (1u << kFastBit);

  // Which buttons are shown: a GBA has L and R, a Game Boy doesn't.
  enum class Layout { Gba, Gb };
  struct Area {
    float x = 0, y = 0, w = 0, h = 0;
    bool operator==(const Area&) const = default;
  };
  struct Setup {
    int width = 0, height = 0;  // the screen, pixels
    float density = 1;          // pixels per dp
    float scale = 1;            // the player's size choice (1: normal)
    bool upright = false;       // portrait: the controls get `area` below the picture
    Area area;                  // where the controls go (upright: below the picture; sideways: the screen)
    Area safe;                  // the screen less its notches and rounded corners
    Layout layout = Layout::Gba;
    bool operator==(const Setup&) const = default;
  };
  void configure(const Setup& setup);

  // A finger event (SDL_EVENT_FINGER_*). True when it touched a control.
  bool handle(const SDL_Event& e);
  // Whether a point (pixels) is on a control: a click made from that touch must not act as a click.
  bool hits(float x, float y) const;
  // All fingers lifted (the game paused, a menu opened).
  void release_all();

  // The console's buttons held now, one bit per input.hpp N64Button.
  uint32_t buttons() const;
  // Buttons pressed since the last call (the console's and the app's): for a tap's vibration, and
  // the app's own buttons.
  uint32_t take_presses();
  // Fast-forward shown as on.
  void set_fast_shown(bool on) { fast_on_ = on; }

  // Where everything is, for tests: each button (bit, centre, size in pixels) and the D-pad.
  struct Placed {
    int bit;
    float x, y, w, h;
  };
  std::vector<Placed> placed() const;
  float pad_x() const { return pad_x_; }
  float pad_y() const { return pad_y_; }
  float pad_r() const { return pad_r_; }
  // Where messages go (the top of them, pixels), clear of the controls: upright, under the app's
  // buttons below the picture; sideways, at the top between them.
  float message_y() const { return message_y_; }

  // `opacity`: 0..1, how solid the controls are drawn.
  void draw(Ui& ui, float opacity) const;

 private:
  struct Button {
    int bit;               // N64Button, or kMenuBit / kFastBit
    float x, y, w, h;      // centre and size, pixels
    std::string label;
    bool round;
  };
  // What a point presses: buttons' bits (the D-pad's directions included).
  uint32_t at(float x, float y) const;
  void place();  // works out where everything goes

  Setup setup_;
  float pad_x_ = 0, pad_y_ = 0, pad_r_ = 0;  // the D-pad: centre and radius
  float message_y_ = 0;
  std::vector<Button> buttons_;
  std::map<SDL_FingerID, uint32_t> fingers_;  // what each finger presses
  uint32_t presses_ = 0;
  bool fast_on_ = false;
};

}  // namespace p64
