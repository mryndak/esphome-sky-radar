#pragma once
// The live traffic picture: merges ADS-B snapshots and OGN beacons, expires stale targets,
// keeps short histories and detects landings / take-offs at the configured airport.

#include "routes.h"
#include "types.h"

namespace esphome {
namespace sky_radar {

/// Flight phase of `a` relative to `ap` (pure function, used by Traffic and the tests).
/// Sets a.runway for FINAL / DEPARTURE when the runway can be told.
Phase detect_phase(Aircraft &a, const Airport &ap);

class Traffic {
 public:
  void set_home(double lat, double lon) {
    home_lat_ = lat;
    home_lon_ = lon;
  }
  void set_range_km(float km) { range_km_ = km; }
  float range_km() const { return range_km_; }
  void set_airport(const Airport *ap) { airport_ = ap; }
  void set_max_aircraft(size_t n) { max_aircraft_ = n; }
  void set_timeouts(uint32_t adsb_ms, uint32_t ogn_ms) {
    adsb_timeout_ms_ = adsb_ms;
    ogn_timeout_ms_ = ogn_ms;
  }

  /// Merge a fresh ADS-B snapshot (all aircraft returned by one request).
  void merge_adsb(const std::vector<Aircraft> &snapshot);
  /// Merge one OGN beacon. Ignored while the same aircraft is fresh from ADS-B.
  void update_ogn(const Aircraft &a);

  /// Housekeeping, derived values, phases and movement detection. Call about once a second.
  /// New movements are appended to `events`.
  void tick(uint32_t now_ms, int64_t now_epoch, std::vector<Movement> &events, const RouteCache *routes);

  /// Aircraft within range, nearest first (valid after tick()).
  const std::vector<Aircraft> &visible() const { return visible_; }
  const Aircraft *find_visible(const char *id) const;
  int count(Kind k) const;
  int count_visible() const { return static_cast<int>(visible_.size()); }
  void clear() {
    all_.clear();
    visible_.clear();
  }

 private:
  void apply_live_fields_(Aircraft &dst, const Aircraft &src);
  void record_history_(Aircraft &a, uint32_t now_ms);
  void detect_movement_(Aircraft &a, uint32_t now_ms, int64_t now_epoch, std::vector<Movement> &events,
                        const RouteCache *routes);
  void landed_out_of_coverage_(const Aircraft &a, uint32_t now_ms, int64_t now_epoch, std::vector<Movement> &events,
                               const RouteCache *routes);
  Movement make_movement_(const Aircraft &a, MovementType t, int runway, int64_t now_epoch,
                          const RouteCache *routes) const;

  double home_lat_{0}, home_lon_{0};
  float range_km_{25};
  const Airport *airport_{nullptr};
  size_t max_aircraft_{60};
  uint32_t adsb_timeout_ms_{60000};
  uint32_t ogn_timeout_ms_{120000};
  std::vector<Aircraft> all_;
  std::vector<Aircraft> visible_;
};

}  // namespace sky_radar
}  // namespace esphome
