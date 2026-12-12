#pragma once
// Touch gesture recognition: tap, long press and swipes, tuned for a resistive panel (XPT2046),
// whose readings jitter by a few pixels and sometimes drop out for a sample.

#include <cstdint>

namespace esphome {
namespace sky_radar {

enum class GestureType : uint8_t { NONE = 0, TAP, LONG_PRESS, SWIPE_LEFT, SWIPE_RIGHT, SWIPE_UP, SWIPE_DOWN };

struct Gesture {
  GestureType type{GestureType::NONE};
  int16_t x{0}, y{0};    // where the finger went down
  int16_t dx{0}, dy{0};  // total movement
};

class GestureRecognizer {
 public:
  void set_thresholds(int swipe_px, int tap_px, uint32_t long_press_ms) {
    swipe_px_ = swipe_px;
    tap_px_ = tap_px;
    long_press_ms_ = long_press_ms;
  }

  /// Finger down (first sample of a touch).
  void down(int x, int y, uint32_t now_ms);
  /// Further samples while touching.
  void move(int x, int y, uint32_t now_ms);
  /// Finger up: returns TAP / SWIPE_* (NONE if a long press already fired or it was ambiguous).
  Gesture up(uint32_t now_ms);
  /// Call regularly while touching: returns LONG_PRESS once when the finger stayed put long enough.
  Gesture poll(uint32_t now_ms);

  bool touching() const { return touching_; }

 private:
  bool touching_{false};
  bool long_fired_{false};
  bool moved_{false};
  int16_t x0_{0}, y0_{0}, x_{0}, y_{0};
  uint32_t t0_{0};
  int swipe_px_{45};
  int tap_px_{14};
  uint32_t long_press_ms_{800};
};

}  // namespace sky_radar
}  // namespace esphome
