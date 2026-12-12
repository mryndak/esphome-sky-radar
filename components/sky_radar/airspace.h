#pragma once
// Airspace reservations from the Polish ANSP (PAŻP / PANSA) Airspace Use Plan: the public GeoJSON behind
// https://airspace.pansa.pl (map-configuration/uup). Free and keyless. Each feature is a zone (TRA, TSA, D, R,
// ADHOC, ATZ...) with its polygon and today's reservations (time, levels, unit, remarks, PLANNED / ACTIVATED).

#include <ArduinoJson.h>

#include <cstdint>

#include "types.h"

namespace esphome {
namespace sky_radar {

static const int ZONE_PTS = 32;

struct Zone {
  char designator[14]{};
  char type[8]{};      // TRA, TSA, D, R, ADHOC, ATZ, NPZ...
  char lower[8]{};     // GND, A061 (x100 ft AMSL), F095 (flight level)
  char upper[8]{};
  char remarks[40]{};  // e.g. "NOT.D8667/26", "BSP/UAV", "F16/W"
  char unit[10]{};
  int64_t start{0}, end{0};
  bool activated{false};  // reservationStatus ACTIVATED (otherwise PLANNED)
  bool inside{false};     // home position lies inside the polygon
  float dist_km{0};       // home to the nearest polygon vertex (0 when inside)
  int lower_ft{0};        // for sorting / "reaches the ground"
  // Simplified outline for the radar (lat/lon).
  float lat[ZONE_PTS]{}, lon[ZONE_PTS]{};
  uint8_t n{0};
};

void airspace_build_filter(JsonDocument &filter);

/// Read one feature. Picks the reservation that is current at `now` (else the next one within 24 h).
/// Returns false when the zone is farther than `max_km` or has no current / upcoming reservation.
bool parse_zone(JsonObject feature, double home_lat, double home_lon, double max_km, int64_t now, Zone &z);

/// Level string ("GND", "A061", "F095") to feet (AMSL / flight level approximated as feet).
int zone_level_ft(const char *s);

/// Severity of a zone for alerts: R / ADHOC / D active over or near home are WARNING, the rest INFO.
Severity zone_severity(const Zone &z, int64_t now);

/// Is the reservation running now?
inline bool zone_active(const Zone &z, int64_t now) { return now >= z.start && (z.end == 0 || now < z.end); }

}  // namespace sky_radar
}  // namespace esphome
