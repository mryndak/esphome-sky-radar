#pragma once
// Parser for OGN (Open Glider Network) APRS position beacons, e.g.
//   FLRDDA5BA>OGFLR,qAS,LFMX:/165829h4415.41N/00600.03E'342/049/A=005524 !W52! id21DDA5BA -454fpm -1.1rot
// Aircraft that ask not to be tracked (no-track / stealth bits) are rejected, as the OGN data policy requires.

#include "types.h"

namespace esphome {
namespace sky_radar {

enum class OgnResult : uint8_t {
  OK = 0,
  COMMENT,     // server line starting with '#'
  NOT_POSITION,  // status beacon or anything that is not an aircraft position
  DUPLICATE_ADSB,  // ADS-B relayed through OGN: we already have it from the ADS-B feed
  NO_TRACK,    // the pilot opted out of tracking
  MALFORMED,
};

/// Parse one APRS line. On OK, `out` holds the aircraft (callsign empty, id = OGN name or ICAO hex).
OgnResult parse_ogn_line(const char *line, Aircraft &out, uint32_t now_ms);

/// Build the APRS-IS login line with a range filter around the given point.
void ogn_login_line(char *buf, size_t n, double lat, double lon, int radius_km, const char *app_version);

}  // namespace sky_radar
}  // namespace esphome
