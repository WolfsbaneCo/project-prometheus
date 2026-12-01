// The touch controls (src/touch.cpp): where they go on a phone held sideways and upright, what a
// finger presses, sizes that stay the same in dp on any phone.
#include <cmath>
#include <cstdio>

#include "input.hpp"
#include "touch.hpp"

using p64::TouchControls;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)

static TouchControls::Setup phone(int w, int h, float density, bool upright, float pic_bottom = 0) {
  TouchControls::Setup s;
  s.width = w;
  s.height = h;
  s.density = density;
  s.upright = upright;
  s.area = upright ? TouchControls::Area{0, pic_bottom, float(w), float(h) - pic_bottom} : TouchControls::Area{0, 0, float(w), float(h)};
  s.safe = {0, 0, float(w), float(h)};
  return s;
}

static SDL_Event finger(SDL_EventType type, SDL_FingerID id, float x, float y, const TouchControls::Setup& s) {
  SDL_Event e{};
  e.type = type;
  e.tfinger.fingerID = id;
  e.tfinger.x = x / float(s.width);
  e.tfinger.y = y / float(s.height);
  return e;
}

static const TouchControls::Placed* find(const std::vector<TouchControls::Placed>& p, int bit) {
  for (const auto& b : p) {
    if (b.bit == bit) return &b;
  }
  return nullptr;
}

int main() {
  using namespace p64;
  // A phone held sideways (2400 x 1080, 2.75 pixels per dp).
  TouchControls t;
  const auto side = phone(2400, 1080, 2.75f, false);
  t.configure(side);
  auto placed = t.placed();
  for (int bit : {int(kA), int(kB), int(kL), int(kR), int(kStart), int(kZ), TouchControls::kMenuBit, TouchControls::kFastBit}) CHECK(find(placed, bit) != nullptr);
  // Every control on the screen; the D-pad on the left, A and B on the right, both low.
  for (const auto& b : placed) CHECK(b.x - b.w / 2 >= 0 && b.x + b.w / 2 <= 2400 && b.y - b.h / 2 >= 0 && b.y + b.h / 2 <= 1080);
  CHECK(t.pad_x() < 600 && t.pad_y() > 540);
  CHECK(find(placed, kA)->x > 1800 && find(placed, kA)->y > 540);
  CHECK(find(placed, kA)->x > find(placed, kB)->x && find(placed, kA)->y < find(placed, kB)->y);  // A above and right of B

  // The D-pad: up, then rolling the thumb to up-right and to right without lifting it.
  const float px = t.pad_x(), py = t.pad_y(), r = t.pad_r();
  CHECK(t.handle(finger(SDL_EVENT_FINGER_DOWN, 1, px, py - r * 0.8f, side)));
  CHECK(t.buttons() == (1u << kDUp));
  t.handle(finger(SDL_EVENT_FINGER_MOTION, 1, px + r * 0.6f, py - r * 0.6f, side));
  CHECK(t.buttons() == ((1u << kDUp) | (1u << kDRight)));
  t.handle(finger(SDL_EVENT_FINGER_MOTION, 1, px + r * 0.8f, py, side));
  CHECK(t.buttons() == (1u << kDRight));
  t.handle(finger(SDL_EVENT_FINGER_MOTION, 1, px + 2, py, side));  // the dead centre presses nothing
  CHECK(t.buttons() == 0);

  // A second finger on A while the first holds left; sliding from A to B moves the press.
  t.handle(finger(SDL_EVENT_FINGER_MOTION, 1, px - r * 0.8f, py, side));
  const auto* a = find(placed, kA);
  const auto* b = find(placed, kB);
  CHECK(t.handle(finger(SDL_EVENT_FINGER_DOWN, 2, a->x, a->y, side)));
  CHECK(t.buttons() == ((1u << kDLeft) | (1u << kA)));
  t.handle(finger(SDL_EVENT_FINGER_MOTION, 2, b->x, b->y, side));
  CHECK(t.buttons() == ((1u << kDLeft) | (1u << kB)));
  t.handle(finger(SDL_EVENT_FINGER_UP, 2, 0, 0, side));
  t.handle(finger(SDL_EVENT_FINGER_UP, 1, 0, 0, side));
  CHECK(t.buttons() == 0);
  t.take_presses();

  // Menu and Fast-forward: the app's own, not the game's; a tap is reported once.
  const auto* menu = find(placed, TouchControls::kMenuBit);
  CHECK(t.handle(finger(SDL_EVENT_FINGER_DOWN, 3, menu->x, menu->y, side)));
  CHECK(t.buttons() == 0);
  CHECK(t.take_presses() == (1u << TouchControls::kMenuBit));
  CHECK(t.take_presses() == 0);
  t.handle(finger(SDL_EVENT_FINGER_UP, 3, 0, 0, side));
  // Start, Select (the GBA's Select is the N64-style Z), L.
  for (int bit : {int(kStart), int(kZ), int(kL)}) {
    const auto* p = find(placed, bit);
    t.handle(finger(SDL_EVENT_FINGER_DOWN, 4, p->x, p->y, side));
    CHECK(t.buttons() == (1u << bit));
    t.handle(finger(SDL_EVENT_FINGER_UP, 4, 0, 0, side));
  }
  // The middle of the screen (the picture) is not the controls'.
  CHECK(!t.handle(finger(SDL_EVENT_FINGER_DOWN, 6, 1200, 500, side)));

  // The same phone upright, the picture at the top (1080 x 720): everything below it.
  TouchControls u;
  const auto up = phone(1080, 2400, 2.75f, true, 720);
  u.configure(up);
  for (const auto& p : u.placed()) CHECK(p.y - p.h / 2 >= 720 && p.y + p.h / 2 <= 2400);
  CHECK(u.pad_y() - u.pad_r() >= 720 && u.pad_x() < 540);
  CHECK(find(u.placed(), kA)->x > 540);
  // Low down, where the thumbs rest: the D-pad's bottom within 120 dp of the screen's, Start and
  // Select below it; the app's buttons right under the picture; messages go between those and L/R.
  CHECK(u.pad_y() + u.pad_r() > 2400 - 120 * 2.75f);
  CHECK(find(u.placed(), kStart)->y > u.pad_y() + u.pad_r());
  const auto* umenu = find(u.placed(), TouchControls::kMenuBit);
  CHECK(umenu && umenu->y - umenu->h / 2 < 720 + 30 * 2.75f);
  CHECK(umenu && u.message_y() >= umenu->y + umenu->h / 2);
  CHECK(u.message_y() + 60 * 2.75f < find(u.placed(), kL)->y - find(u.placed(), kL)->h / 2);
  // A short phone (16:9, 360 x 640 dp) upright still fits everything below the picture.
  TouchControls sh;
  sh.configure(phone(990, 1760, 2.75f, true, 990 / 1.5f));
  for (const auto& p : sh.placed()) CHECK(p.y - p.h / 2 >= 990 / 1.5f && p.y + p.h / 2 <= 1760);
  CHECK(sh.pad_y() - sh.pad_r() > find(sh.placed(), kL)->y + find(sh.placed(), kL)->h / 2);

  // The same size in dp on a phone with another density: a button is as big under the thumb.
  TouchControls lo;
  lo.configure(phone(1600, 720, 2.0f, false));
  CHECK(std::abs(find(lo.placed(), kA)->w / 2.0f - find(placed, kA)->w / 2.75f) < 0.5f);
  CHECK(std::abs(lo.pad_r() / 2.0f - t.pad_r() / 2.75f) < 0.5f);

  // A Game Boy has no L and R.
  auto gb = side;
  gb.layout = TouchControls::Layout::Gb;
  TouchControls g;
  g.configure(gb);
  CHECK(find(g.placed(), kL) == nullptr && find(g.placed(), kR) == nullptr);

  std::printf("touch controls tests: %s (%d failures)\n", fails ? "FAILED" : "all passed", fails);
  return fails ? 1 : 0;
}
