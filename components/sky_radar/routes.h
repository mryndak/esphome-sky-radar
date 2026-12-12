#pragma once
// Flight routes (origin / destination) from https://api.adsbdb.com/v0/callsign/<CALLSIGN>

#include <ArduinoJson.h>

#include "types.h"

namespace esphome {
namespace sky_radar {

void route_build_filter(JsonDocument &filter);

/// Parse an adsbdb answer. A "unknown callsign" answer gives known=false (cached as a negative result).
void parse_adsbdb_route(JsonDocument &doc, const char *callsign, RouteInfo &out);

/// Small LRU cache of routes by callsign.
class RouteCache {
 public:
  explicit RouteCache(size_t capacity = 24) : cap_(capacity) {}
  const RouteInfo *find(const char *callsign) const;
  void put(const RouteInfo &r);
  void clear() { items_.clear(); }
  /// Drop entries older than max_age_ms (routes change between flights with the same callsign).
  void expire(uint32_t now_ms, uint32_t max_age_ms);

 private:
  size_t cap_;
  std::vector<RouteInfo> items_;  // most recently used at the back
};

}  // namespace sky_radar
}  // namespace esphome
