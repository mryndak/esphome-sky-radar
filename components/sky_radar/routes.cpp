#include "routes.h"

#include <cstring>

namespace esphome {
namespace sky_radar {

void route_build_filter(JsonDocument &filter) {
  filter.clear();
  JsonObject fr = filter["response"]["flightroute"].to<JsonObject>();
  fr["airline"]["name"] = true;
  for (const char *end : {"origin", "destination"}) {
    JsonObject e = fr[end].to<JsonObject>();
    for (const char *f : {"iata_code", "icao_code", "municipality", "latitude", "longitude"}) e[f] = true;
  }
}

void parse_adsbdb_route(JsonDocument &doc, const char *callsign, RouteInfo &out) {
  out = RouteInfo();
  copy_str(out.callsign, callsign);
  JsonObject fr = doc["response"]["flightroute"];
  if (fr.isNull()) return;
  JsonObject o = fr["origin"], d = fr["destination"];
  if (o.isNull() || d.isNull()) return;
  out.known = true;
  copy_str(out.from_iata, o["iata_code"] | "");
  copy_str(out.from_icao, o["icao_code"] | "");
  copy_str(out.from_city, o["municipality"] | "");
  out.from_lat = o["latitude"] | 0.0;
  out.from_lon = o["longitude"] | 0.0;
  copy_str(out.to_iata, d["iata_code"] | "");
  copy_str(out.to_icao, d["icao_code"] | "");
  copy_str(out.to_city, d["municipality"] | "");
  out.to_lat = d["latitude"] | 0.0;
  out.to_lon = d["longitude"] | 0.0;
  copy_str(out.airline, fr["airline"]["name"] | "");
}

const RouteInfo *RouteCache::find(const char *callsign) const {
  for (const RouteInfo &r : items_)
    if (strcmp(r.callsign, callsign) == 0) return &r;
  return nullptr;
}

void RouteCache::put(const RouteInfo &r) {
  for (size_t i = 0; i < items_.size(); i++) {
    if (strcmp(items_[i].callsign, r.callsign) == 0) {
      items_.erase(items_.begin() + static_cast<long>(i));
      break;
    }
  }
  if (items_.size() >= cap_) items_.erase(items_.begin());
  items_.push_back(r);
}

void RouteCache::expire(uint32_t now_ms, uint32_t max_age_ms) {
  for (size_t i = 0; i < items_.size();) {
    if (now_ms - items_[i].fetched_ms > max_age_ms)
      items_.erase(items_.begin() + static_cast<long>(i));
    else
      i++;
  }
}

}  // namespace sky_radar
}  // namespace esphome
