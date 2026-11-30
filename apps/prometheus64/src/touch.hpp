// On-screen controls for a touch screen (the Android app; on a computer with P64_TOUCH=1, where the
// mouse stands in for a finger). Drawn over the sides of the game picture, see-through, and played
// with several fingers at once: a D-pad that takes the eight directions (a thumb rolls from one to
// the next without lifting), the face buttons, the shoulder buttons and Start/Select. A finger that
// slides from one button onto another moves the press with it, as on a handheld.
//
// They press the same buttons a controller does (the N64-style buttons the rest of the app maps to
// each console, input.hpp), for player 1.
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
  // Which buttons are shown: a GBA has L and R, a Game Boy doesn't.
  enum class Layout { Gba, Gb };
  void set_layout(Layout layout);
  // The screen's size in pixels.
  void resize(int width, int height);

  // A finger event (SDL_EVENT_FINGER_*). True when it touched a control.
  bool handle(const SDL_Event& e);
  // Whether a point (pixels) is on a control: a click made from that touch must not act as a click.
  bool hits(float x, float y) const;
  // All fingers lifted (the game paused, a menu opened).
  void release_all();

  // The buttons held now, one bit per input.hpp N64Button.
  uint32_t buttons() const;
  void draw(Ui& ui) const;

 private:
  struct Button {
    int bit;               // N64Button
    float x, y, w, h;      // centre and size, pixels
    std::string label;
    bool round;
  };
  // What a point presses: buttons' bits (the D-pad's directions included).
  uint32_t at(float x, float y) const;
  void place();  // works out where everything goes

  Layout layout_ = Layout::Gba;
  int width_ = 0, height_ = 0;
  float pad_x_ = 0, pad_y_ = 0, pad_r_ = 0;  // the D-pad: centre and radius
  std::vector<Button> buttons_;
  std::map<SDL_FingerID, uint32_t> fingers_;  // what each finger presses
};

}  // namespace p64
