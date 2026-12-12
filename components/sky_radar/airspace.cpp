#include "airspace.h"
#include "geo.h"
#include "notam.h"

#include <cstdlib>
#include <cstring>

namespace esphome {
namespace sky_radar {

void airspace_build_filter(JsonDocument &filter) {
  filter.clear();
  JsonObject p = filter["properties"].to<JsonObject>();
  p["designator"] = true;
  p["airspaceElementType"] = true;
  JsonObject r = p["airspaceReservations"].add<JsonObject>();
  for (const char *f : {"startDate", "endDate", "lowerAltitude", "upperAltitude", "unit", "remarks", "reservationStatus"})
    r[f] = true;
  JsonObject g = filter["geometry"].to<JsonObject>();
  g["type"] = true;
  g["coordinates"] = true;
}

int zone_level_ft(const char *s) {
  if (s == nullptr || *s == 0 || strncmp(s, "GND", 3) == 0 || strncmp(s, "SFC", 3) == 0) return 0;
  if (s[0] == 'A' || s[0] == 'F') return atoi(s + 1) * 100;
  return atoi(s);
}

Severity zone_severity(const Zone &z, int64_t now) {
  if (!zone_active(z, now)) return Severity::INFO;
  const bool hard = strcmp(z.type, "R") == 0 || strcmp(z.type, "ADHOC") == 0 || strcmp(z.type, "D") == 0 ||
                    strcmp(z.type, "P") == 0;
  if (z.inside && (hard || z.activated)) return Severity::WARNING;
  if (hard && z.activated && z.dist_km < 25) return Severity::WARNING;
  return Severity::INFO;
}

/// Even-odd point in polygon (lon = x, lat = y).
static bool point_in_ring(JsonArray ring, double lat, double lon) {
  bool in = false;
  double px = 0, py = 0;
  bool first = true;
  for (JsonArray pt : ring) {
    const double x = pt[0].as<double>(), y = pt[1].as<double>();
    if (!first && ((y > lat) != (py > lat)) && (lon < (px - x) * (lat - y) / (py - y) + x)) in = !in;
    px = x;
    py = y;
    first = false;
  }
  return in;
}

bool parse_zone(JsonObject feature, double home_lat, double home_lon, double max_km, int64_t now, Zone &z) {
  z = Zone();
  JsonObject p = feature["properties"];
  copy_str(z.designator, p["designator"] | "");
  copy_str(z.type, p["airspaceElementType"] | "");
  if (!z.designator[0]) return false;

  // Reservation: the current one (prefer ACTIVATED), else the earliest upcoming within 24 h.
  bool found = false;
  JsonArray reservations = p["airspaceReservations"].as<JsonArray>();
  for (JsonObject r : reservations) {
    const int64_t s = parse_iso8601(r["startDate"] | ""), e = parse_iso8601(r["endDate"] | "");
    if (s <= 0) continue;
    const bool act = strcmp(r["reservationStatus"] | "", "ACTIVATED") == 0;
    const bool current = now >= s && (e == 0 || now < e);
    const bool upcoming = s > now && s - now <= 24 * 3600;
    if (!current && !upcoming) continue;
    const bool better = !found || (current && !zone_active(z, now)) || (current && act && !z.activated) ||
                        (!current && !zone_active(z, now) && s < z.start);
    if (!better) continue;
    found = true;
    z.start = s;
    z.end = e;
    z.activated = act;
    copy_str(z.lower, r["lowerAltitude"] | "");
    copy_str(z.upper, r["upperAltitude"] | "");
    copy_str(z.unit, r["unit"] | "");
    copy_str(z.remarks, r["remarks"] | "");
  }
  if (!found) return false;
  z.lower_ft = zone_level_ft(z.lower);

  JsonObject g = feature["geometry"];
  JsonArray rings = g["coordinates"].as<JsonArray>();
  if (strcmp(g["type"] | "", "MultiPolygon") == 0) rings = rings[0].as<JsonArray>();  // first polygon only
  JsonArray outer = rings[0].as<JsonArray>();
  const size_t total = outer.size();
  if (total < 3) return false;

  z.inside = point_in_ring(outer, home_lat, home_lon);
  double best = 1e9;
  for (JsonArray pt : outer) {
    const double d = distance_km(home_lat, home_lon, pt[1].as<double>(), pt[0].as<double>());
    if (d < best) best = d;
  }
  z.dist_km = z.inside ? 0.0f : static_cast<float>(best);
  if (!z.inside && best > max_km) return false;

  // Keep an evenly decimated outline.
  const size_t step = (total + ZONE_PTS - 1) / ZONE_PTS;
  size_t i = 0;
  for (JsonArray pt : outer) {
    if (i++ % step != 0 || z.n >= ZONE_PTS) continue;
    z.lon[z.n] = pt[0].as<float>();
    z.lat[z.n] = pt[1].as<float>();
    z.n++;
  }
  return true;
}

}  // namespace sky_radar
}  // namespace esphome
