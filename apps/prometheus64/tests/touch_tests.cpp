// The touch controls (src/touch.cpp): where a finger lands, what it presses, on a phone-shaped screen.
#include <cstdio>

#include "input.hpp"
#include "touch.hpp"

using p64::TouchControls;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)

static SDL_Event finger(SDL_EventType type, SDL_FingerID id, float x, float y) {
  SDL_Event e{};
  e.type = type;
  e.tfinger.fingerID = id;
  e.tfinger.x = x / 2400.0f;
  e.tfinger.y = y / 1080.0f;
  return e;
}

int main() {
  using namespace p64;
  TouchControls t;
  t.resize(2400, 1080);  // a phone held sideways
  const float u = 120;   // a ninth of the height
  const float pad_x = 0.55f * u + 1.75f * u, pad_y = 1080 - 0.75f * u - 1.75f * u;

  // The D-pad: up, then rolling the thumb to up-right and to right without lifting it.
  CHECK(t.handle(finger(SDL_EVENT_FINGER_DOWN, 1, pad_x, pad_y - 150)));
  CHECK(t.buttons() == (1u << kDUp));
  t.handle(finger(SDL_EVENT_FINGER_MOTION, 1, pad_x + 110, pad_y - 110));
  CHECK(t.buttons() == ((1u << kDUp) | (1u << kDRight)));
  t.handle(finger(SDL_EVENT_FINGER_MOTION, 1, pad_x + 150, pad_y + 5));
  CHECK(t.buttons() == (1u << kDRight));
  // The dead centre presses nothing.
  t.handle(finger(SDL_EVENT_FINGER_MOTION, 1, pad_x + 5, pad_y));
  CHECK(t.buttons() == 0);

  // A second finger on A while the first holds left: both.
  t.handle(finger(SDL_EVENT_FINGER_MOTION, 1, pad_x - 150, pad_y));
  CHECK(t.handle(finger(SDL_EVENT_FINGER_DOWN, 2, 2400 - 1.4f * u, 1080 - 3.2f * u)));
  CHECK(t.buttons() == ((1u << kDLeft) | (1u << kA)));
  // Sliding from A to B moves the press.
  t.handle(finger(SDL_EVENT_FINGER_MOTION, 2, 2400 - 3.5f * u, 1080 - 2.1f * u));
  CHECK(t.buttons() == ((1u << kDLeft) | (1u << kB)));
  t.handle(finger(SDL_EVENT_FINGER_UP, 2, 0, 0));
  t.handle(finger(SDL_EVENT_FINGER_UP, 1, 0, 0));
  CHECK(t.buttons() == 0);

  // Start, Select (the GBA's Select is the N64-style Z), L and R.
  t.handle(finger(SDL_EVENT_FINGER_DOWN, 3, 1200 + 1.35f * u, 1080 - 0.55f * u));
  CHECK(t.buttons() == (1u << kStart));
  t.handle(finger(SDL_EVENT_FINGER_UP, 3, 0, 0));
  t.handle(finger(SDL_EVENT_FINGER_DOWN, 4, 1200 - 1.35f * u, 1080 - 0.55f * u));
  CHECK(t.buttons() == (1u << kZ));
  t.handle(finger(SDL_EVENT_FINGER_UP, 4, 0, 0));
  t.handle(finger(SDL_EVENT_FINGER_DOWN, 5, 1.9f * u, 2.1f * u));
  CHECK(t.buttons() == (1u << kL));
  t.release_all();
  CHECK(t.buttons() == 0);

  // The middle of the screen (the picture) and the Menu button's corner are not the controls'.
  CHECK(!t.handle(finger(SDL_EVENT_FINGER_DOWN, 6, 1200, 500)));
  CHECK(!t.hits(2400 - 60, 50));
  CHECK(t.buttons() == 0);

  // A Game Boy has no L and R: that corner is free.
  t.set_layout(TouchControls::Layout::Gb);
  CHECK(!t.handle(finger(SDL_EVENT_FINGER_DOWN, 7, 1.9f * u, 2.1f * u)));

  std::printf("touch controls tests: %s (%d failures)\n", fails ? "FAILED" : "all passed", fails);
  return fails ? 1 : 0;
}
