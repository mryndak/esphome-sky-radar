#pragma once
// Small spherical-earth helpers. Accurate to well under 0.5% within the ~100 km the radar shows.

#include <cmath>

namespace esphome {
namespace sky_radar {

static constexpr double EARTH_RADIUS_KM = 6371.0088;
static constexpr double NM_KM = 1.852;
static constexpr double DEG2RAD = 3.14159265358979323846 / 180.0;

inline double distance_km(double lat1, double lon1, double lat2, double lon2) {
  const double p1 = lat1 * DEG2RAD, p2 = lat2 * DEG2RAD;
  const double dp = (lat2 - lat1) * DEG2RAD, dl = (lon2 - lon1) * DEG2RAD;
  const double a = std::sin(dp / 2) * std::sin(dp / 2) + std::cos(p1) * std::cos(p2) * std::sin(dl / 2) * std::sin(dl / 2);
  return 2 * EARTH_RADIUS_KM * std::atan2(std::sqrt(a), std::sqrt(1 - a));
}

/// Initial great-circle bearing from point 1 to point 2, 0..360 degrees true.
inline double bearing_deg(double lat1, double lon1, double lat2, double lon2) {
  const double p1 = lat1 * DEG2RAD, p2 = lat2 * DEG2RAD, dl = (lon2 - lon1) * DEG2RAD;
  const double y = std::sin(dl) * std::cos(p2);
  const double x = std::cos(p1) * std::sin(p2) - std::sin(p1) * std::cos(p2) * std::cos(dl);
  double b = std::atan2(y, x) / DEG2RAD;
  return b < 0 ? b + 360.0 : b;
}

/// Local east/north offset in km of point 2 from point 1 (equirectangular, fine for the radar).
inline void offset_km(double lat1, double lon1, double lat2, double lon2, double &east, double &north) {
  north = (lat2 - lat1) * DEG2RAD * EARTH_RADIUS_KM;
  east = (lon2 - lon1) * DEG2RAD * EARTH_RADIUS_KM * std::cos((lat1 + lat2) / 2 * DEG2RAD);
}

/// The point reached from (lat, lon) after `km` on initial bearing `brg` (great circle).
inline void destination(double lat, double lon, double brg, double km, double &lat2, double &lon2) {
  const double d = km / EARTH_RADIUS_KM, b = brg * DEG2RAD, p1 = lat * DEG2RAD, l1 = lon * DEG2RAD;
  const double p2 = std::asin(std::sin(p1) * std::cos(d) + std::cos(p1) * std::sin(d) * std::cos(b));
  const double l2 = l1 + std::atan2(std::sin(b) * std::sin(d) * std::cos(p1), std::cos(d) - std::sin(p1) * std::sin(p2));
  lat2 = p2 / DEG2RAD;
  lon2 = l2 / DEG2RAD;
}

/// Signed smallest difference a-b in degrees, -180..180.
inline double angle_diff(double a, double b) {
  double d = std::fmod(a - b, 360.0);
  if (d > 180) d -= 360;
  if (d < -180) d += 360;
  return d;
}

inline double norm360(double a) {
  a = std::fmod(a, 360.0);
  return a < 0 ? a + 360 : a;
}

/// 8-point compass name in Polish (N, NE, E ... use international letters: N, NE, E, SE, S, SW, W, NW).
inline const char *compass8(double deg) {
  static const char *const NAMES[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  int i = static_cast<int>(std::floor(norm360(deg) / 45.0 + 0.5)) % 8;
  return NAMES[i];
}

}  // namespace sky_radar
}  // namespace esphome
