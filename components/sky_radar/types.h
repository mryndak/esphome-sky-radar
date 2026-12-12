#pragma once
// Plain data types shared by the parsers, the traffic model and the UI.
// No ESPHome or ESP-IDF headers here: this file also builds on a PC for the unit tests.

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace esphome {
namespace sky_radar {

/// What kind of aircraft this is, as far as we can tell. Drives the colour and the icon.
enum class Kind : uint8_t {
  UNKNOWN = 0,
  AIRLINE,   // scheduled / commercial ("rejsowe")
  GA,        // general aviation, business, aero clubs
  HELI,      // helicopters, HEMS
  GLIDER,    // gliders, motor gliders (mostly OGN / FLARM)
  PARA,      // paragliders, hang gliders, parachutists
  MILITARY,  // military (ADS-B database flag, known callsigns, US hex range)
  DRONE,     // UAV
  BALLOON,   // balloons, airships
  GROUND,    // ground vehicles / static objects (normally dropped)
};
static const int KIND_COUNT = 10;

enum class Source : uint8_t { ADSB = 0, OGN };

/// Flight phase relative to the configured airport.
enum class Phase : uint8_t {
  NONE = 0,   // overflight / unrelated
  APPROACH,   // descending towards the airport
  FINAL,      // on the extended runway centre line, low: landing
  DEPARTURE,  // climbing away from the airport
  GROUND,     // on the ground at the airport
};

enum class Severity : uint8_t { INFO = 0, WARNING = 1, CRITICAL = 2 };

/// Emergency squawk / status.
enum class Emergency : uint8_t { NONE = 0, GENERAL, RADIO, HIJACK, OTHER };

static const int32_t ALT_UNKNOWN = INT32_MIN;
static const int TRAIL_LEN = 8;
static const int ALT_HIST_LEN = 20;

struct Aircraft {
  char id[12]{};        // ICAO hex ("48AE01") or OGN device name ("FLRDDA5BA")
  char callsign[10]{};  // trimmed flight id, may be empty
  char reg[12]{};       // registration, may be empty
  char type[6]{};       // ICAO type designator, may be empty
  Source source{Source::ADSB};
  Kind kind{Kind::UNKNOWN};
  uint8_t ogn_type{0};  // raw OGN aircraft type (0..15), 0 for ADS-B

  double lat{0}, lon{0};
  int32_t alt_ft{ALT_UNKNOWN};  // barometric (or GNSS) altitude in feet
  bool on_ground{false};
  int16_t vs_fpm{0};
  bool has_vs{false};
  float gs_kt{-1};
  float track{-1};  // degrees true, <0 unknown
  uint16_t squawk{0};
  bool has_squawk{false};
  Emergency emergency{Emergency::NONE};
  bool military{false};
  bool military_alert_type{false};  // fighter / tanker / AWACS: air-defence activity

  uint32_t seen_ms{0};  // millis() of the last position update

  // Derived each cycle.
  float dist_km{0};
  float bearing{0};
  Phase phase{Phase::NONE};
  int8_t runway{-1};  // runway end index for FINAL / DEPARTURE, -1 unknown

  // Movement detection memory.
  bool seen_on_ground{false};
  bool landing_reported{false};
  bool takeoff_reported{false};
  uint32_t final_ms{0};
  int8_t final_runway{-1};
  int32_t final_agl{0};
  float final_thr_km{0};

  // History for the radar trail and the altitude profile.
  float trail_lat[TRAIL_LEN]{};
  float trail_lon[TRAIL_LEN]{};
  uint8_t trail_n{0};
  uint32_t trail_ms{0};
  int16_t alt_hist[ALT_HIST_LEN]{};  // altitude / 10 ft
  uint8_t alt_n{0};
  uint32_t alt_ms{0};

  const char *label() const {
    if (callsign[0]) return callsign;
    if (reg[0]) return reg;
    return id;
  }
};

/// One runway end: the threshold position and the landing direction (true degrees, computed).
struct RunwayEnd {
  std::string name;  // "27"
  double lat{0}, lon{0};
  float heading{0};  // true course when landing on this end
};

struct Airport {
  std::string icao{"EPRZ"};
  std::string iata{"RZE"};
  std::string name{"Rzeszów-Jasionka"};
  int32_t elevation_ft{675};
  std::vector<RunwayEnd> runway_ends;  // pairs: [0]<->[1], [2]<->[3] ...
  double lat{0}, lon{0};               // reference point (midpoint of the first runway)

  /// Fills heading of every end and the reference point. Call after setting the thresholds.
  void finalize();
  int opposite(int end) const { return end ^ 1; }
};

struct Metar {
  bool valid{false};
  int64_t obs_time{0};  // epoch seconds
  int wdir{-2};         // degrees, -1 VRB, -2 unknown
  int wspd{0};          // kt
  int wgst{0};          // kt, 0 none
  int vis_m{-1};        // metres, 9999 = 10 km or more
  bool cavok{false};
  int temp{-99}, dew{-99};
  int qnh{0};
  char cat[6]{};      // VFR / MVFR / IFR / LIFR
  char clouds[24]{};  // "BKN 2000 ft"
  bool cb{false}, ts{false}, fog{false}, snow{false}, freezing{false};
  char wx[24]{};  // present weather tokens, e.g. "-SN BR"
  char raw[128]{};
};

enum class NotamCategory : uint8_t {
  OTHER = 0,
  AERODROME_CLOSED,
  RUNWAY_CLOSED,
  AIRSPACE_CLOSED,
  RESTRICTED_AREA,
  MILITARY_ACTIVITY,
  GNSS,
  NAVAID,
  LIGHTING,
  OBSTACLE,
  DRONES,
  AERODROME_LIMITED,
};

struct Notam {
  char id[16]{};
  char location[6]{};
  char qcode[6]{};  // "FALC"
  Severity severity{Severity::INFO};
  NotamCategory category{NotamCategory::OTHER};
  int64_t start{0};
  int64_t end{0};
  bool has_area{false};
  double q_lat{0}, q_lon{0};
  float q_radius_nm{0};
  bool has_schedule{false};  // D) field present
  char title[48]{};          // Polish short description
  char text[168]{};          // E) message, single line, truncated
};

struct RouteInfo {
  char callsign[10]{};
  bool known{false};
  char from_iata[4]{}, to_iata[4]{};
  char from_icao[5]{}, to_icao[5]{};
  char from_city[24]{}, to_city[24]{};
  double from_lat{0}, from_lon{0}, to_lat{0}, to_lon{0};
  char airline[28]{};
  uint32_t fetched_ms{0};
};

enum class MovementType : uint8_t { LANDING = 0, TAKEOFF, GO_AROUND };

struct Movement {
  int64_t time{0};  // epoch
  MovementType type{MovementType::LANDING};
  char callsign[10]{};
  Kind kind{Kind::UNKNOWN};
  char runway[4]{};
  char other_end[5]{};  // origin (landing) / destination (take-off) IATA if known
  char type_code[6]{};  // ICAO aircraft type
};

/// Copy a C string into a fixed buffer, always terminated.
template<size_t N> inline void copy_str(char (&dst)[N], const char *src) {
  if (src == nullptr) {
    dst[0] = 0;
    return;
  }
  strncpy(dst, src, N - 1);
  dst[N - 1] = 0;
}

const char *kind_name(Kind k);
const char *phase_name(Phase p);
const char *severity_name(Severity s);
const char *movement_name(MovementType t);

}  // namespace sky_radar
}  // namespace esphome
