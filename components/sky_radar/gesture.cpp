#include "gesture.h"

#include <cstdlib>

namespace esphome {
namespace sky_radar {

void GestureRecognizer::down(int x, int y, uint32_t now_ms) {
  touching_ = true;
  long_fired_ = false;
  moved_ = false;
  x0_ = x_ = static_cast<int16_t>(x);
  y0_ = y_ = static_cast<int16_t>(y);
  t0_ = now_ms;
}

void GestureRecognizer::move(int x, int y, uint32_t now_ms) {
  if (!touching_) {
    down(x, y, now_ms);
    return;
  }
  x_ = static_cast<int16_t>(x);
  y_ = static_cast<int16_t>(y);
  if (std::abs(x_ - x0_) > tap_px_ || std::abs(y_ - y0_) > tap_px_) moved_ = true;
}

Gesture GestureRecognizer::poll(uint32_t now_ms) {
  Gesture g;
  if (touching_ && !long_fired_ && !moved_ && now_ms - t0_ >= long_press_ms_) {
    long_fired_ = true;
    g.type = GestureType::LONG_PRESS;
    g.x = x0_;
    g.y = y0_;
  }
  return g;
}

Gesture GestureRecognizer::up(uint32_t now_ms) {
  Gesture g;
  if (!touching_) return g;
  touching_ = false;
  g.x = x0_;
  g.y = y0_;
  g.dx = static_cast<int16_t>(x_ - x0_);
  g.dy = static_cast<int16_t>(y_ - y0_);
  if (long_fired_) return g;
  const int ax = std::abs(g.dx), ay = std::abs(g.dy);
  if (!moved_) {
    g.type = now_ms - t0_ >= long_press_ms_ ? GestureType::LONG_PRESS : GestureType::TAP;
    return g;
  }
  // A swipe must be long enough and clearly along one axis.
  if (ax >= swipe_px_ && ax * 2 >= ay * 3) {
    g.type = g.dx < 0 ? GestureType::SWIPE_LEFT : GestureType::SWIPE_RIGHT;
  } else if (ay >= swipe_px_ && ay * 2 >= ax * 3) {
    g.type = g.dy < 0 ? GestureType::SWIPE_UP : GestureType::SWIPE_DOWN;
  }
  return g;
}

}  // namespace sky_radar
}  // namespace esphome
