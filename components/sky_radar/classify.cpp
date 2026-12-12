#include "classify.h"
#include "geo.h"

#include <cctype>
#include <cstdlib>
#include <cstring>

namespace esphome {
namespace sky_radar {

const char *kind_name(Kind k) {
  switch (k) {
    case Kind::AIRLINE:
      return "rejsowy";
    case Kind::GA:
      return "GA";
    case Kind::HELI:
      return "śmigłowiec";
    case Kind::GLIDER:
      return "szybowiec";
    case Kind::PARA:
      return "paralotnia";
    case Kind::MILITARY:
      return "wojskowy";
    case Kind::DRONE:
      return "dron";
    case Kind::BALLOON:
      return "balon";
    case Kind::GROUND:
      return "naziemny";
    default:
      return "nieznany";
  }
}

const char *phase_name(Phase p) {
  switch (p) {
    case Phase::APPROACH:
      return "PODEJŚCIE";
    case Phase::FINAL:
      return "LĄDOWANIE";
    case Phase::DEPARTURE:
      return "START";
    case Phase::GROUND:
      return "NA ZIEMI";
    default:
      return "";
  }
}

const char *severity_name(Severity s) {
  switch (s) {
    case Severity::CRITICAL:
      return "critical";
    case Severity::WARNING:
      return "warning";
    default:
      return "info";
  }
}

const char *movement_name(MovementType t) {
  switch (t) {
    case MovementType::TAKEOFF:
      return "start";
    case MovementType::GO_AROUND:
      return "odejście";
    default:
      return "lądowanie";
  }
}

void Airport::finalize() {
  for (size_t i = 0; i + 1 < runway_ends.size(); i += 2) {
    RunwayEnd &a = runway_ends[i], &b = runway_ends[i + 1];
    // Landing on end A means flying from A towards B.
    a.heading = static_cast<float>(bearing_deg(a.lat, a.lon, b.lat, b.lon));
    b.heading = static_cast<float>(bearing_deg(b.lat, b.lon, a.lat, a.lon));
  }
  if (runway_ends.size() >= 2) {
    lat = (runway_ends[0].lat + runway_ends[1].lat) / 2;
    lon = (runway_ends[0].lon + runway_ends[1].lon) / 2;
  }
}

static bool starts_with(const char *s, const char *prefix) { return strncmp(s, prefix, strlen(prefix)) == 0; }

bool is_airline_callsign(const char *cs) {
  if (cs == nullptr) return false;
  size_t n = strlen(cs);
  if (n < 4 || n > 8) return false;
  for (int i = 0; i < 3; i++)
    if (!isupper(static_cast<unsigned char>(cs[i]))) return false;
  if (!isdigit(static_cast<unsigned char>(cs[3]))) return false;
  for (size_t i = 4; i < n; i++)
    if (!isalnum(static_cast<unsigned char>(cs[i]))) return false;
  return !is_military_callsign(cs);
}

// ICAO telephony designators / tactical callsign prefixes frequently seen over south-east Poland.
static const char *const MIL_PREFIXES[] = {
    "RCH",   "CNV",  "PLF",  "NATO", "GAF",  "BAF",  "RRR",   "IAM",  "CFC",   "ASCOT", "DUKE", "LAGR", "FORTE",
    "HOMER", "SAM",  "SPAR", "REACH", "NAVY", "PAT",  "HKY",   "CTM",  "FAF",   "HUF",   "CEF",  "AME",  "SVF",
    "MMF",   "LITH", "QID",  "BRK",  "TOPCAT", "NCHO", "JAKE", "SHELL", "ETHYL", "POLO", "MAGMA", "ORDER", "FFRG",
};

bool is_military_callsign(const char *cs) {
  if (cs == nullptr || !cs[0]) return false;
  for (const char *p : MIL_PREFIXES) {
    size_t n = strlen(p);
    if (strncmp(cs, p, n) == 0) {
      // The prefix must be followed by a digit (RCH871, NATO01) so that e.g. "SAMOLOT" does not match.
      char c = cs[n];
      if (c == 0 || isdigit(static_cast<unsigned char>(c))) return true;
    }
  }
  return false;
}

bool is_military_hex(const char *hex) {
  if (hex == nullptr || strlen(hex) < 6 || hex[0] == '~') return false;
  long v = strtol(hex, nullptr, 16);
  // US military block and the UK military block.
  if (v >= 0xADF7C8 && v <= 0xAFFFFF) return true;
  if (v >= 0x43C000 && v <= 0x43CFFF) return true;
  return false;
}

static const char *const AIR_DEFENCE_TYPES[] = {
    "F16", "F35", "F15", "F18", "FA18", "EUFI", "MG29", "SU27", "GRIF", "RFAL", "TOR", "A10",  // fighters
    "K35R", "K35E", "KC46", "A332", "MRTT", "KC10", "K30",                                     // tankers
    "E3TF", "E3CF", "E737", "R135", "GLEX", "RQ4", "Q4", "P8",                                 // AWACS / ISR
};

bool is_air_defence_type(const char *type) {
  if (type == nullptr || !type[0]) return false;
  for (const char *t : AIR_DEFENCE_TYPES)
    if (strcmp(type, t) == 0) return true;
  return false;
}

// ICAO type designators of helicopters (prefixes chosen so that no fixed-wing type matches).
static const char *const HELI_PREFIXES[] = {
    "EC",   "AS3",  "AS5",  "AS6",  "A109", "A119", "A129", "A139", "A149", "A169", "A189", "H160", "H60",
    "H47",  "H64",  "MI",   "R22",  "R44",  "R66",  "S76",  "S92",  "S61",  "BK17", "EN28", "EN48", "NH90",
    "PUMA", "W3",   "SW4",  "G2CA", "B06",  "B105", "B212", "B222", "B230", "B407", "B412", "B427", "B429",
    "B505", "UH1",  "H269", "H500", "LYNX", "GAZL", "KMAX",
};

bool is_helicopter_type(const char *type) {
  if (type == nullptr || !type[0]) return false;
  for (const char *p : HELI_PREFIXES)
    if (starts_with(type, p)) return true;
  return false;
}

Kind classify_adsb(const char *callsign, const char *category, int db_flags, const char *type, const char *hex,
                   const char *reg) {
  callsign = callsign ? callsign : "";
  category = category ? category : "";
  type = type ? type : "";
  if ((db_flags & 1) || is_military_callsign(callsign) || is_military_hex(hex)) return Kind::MILITARY;

  if (category[0] == 'B') {
    switch (category[1]) {
      case '1':
        return Kind::GLIDER;
      case '2':
        return Kind::BALLOON;
      case '3':
      case '4':
        return Kind::PARA;
      case '6':
        return Kind::DRONE;
      default:
        break;
    }
  }
  if (category[0] == 'C') return Kind::GROUND;
  if (strcmp(category, "A7") == 0 || is_helicopter_type(type)) return Kind::HELI;
  if (is_airline_callsign(callsign)) return Kind::AIRLINE;
  if (category[0] == 'A' && (category[1] == '3' || category[1] == '4' || category[1] == '5') && callsign[0] &&
      !(reg && reg[0] && starts_with(callsign, reg)))
    return Kind::AIRLINE;
  return Kind::GA;
}

Kind classify_ogn(uint8_t t) {
  switch (t) {
    case 0x1:
      return Kind::GLIDER;
    case 0x2:  // tow plane
    case 0x5:  // drop plane
    case 0x8:  // powered aircraft
    case 0x9:  // jet
      return Kind::GA;
    case 0x3:
      return Kind::HELI;
    case 0x4:  // parachute
    case 0x6:  // hang glider
    case 0x7:  // paraglider
      return Kind::PARA;
    case 0xB:
    case 0xC:
      return Kind::BALLOON;
    case 0xD:
      return Kind::DRONE;
    case 0xE:
    case 0xF:
      return Kind::GROUND;
    default:
      return Kind::UNKNOWN;
  }
}

Emergency emergency_from_squawk(uint16_t sq) {
  switch (sq) {
    case 7500:
      return Emergency::HIJACK;
    case 7600:
      return Emergency::RADIO;
    case 7700:
      return Emergency::GENERAL;
    default:
      return Emergency::NONE;
  }
}

Emergency emergency_from_string(const char *s) {
  if (s == nullptr || !s[0] || strcmp(s, "none") == 0) return Emergency::NONE;
  if (strcmp(s, "general") == 0) return Emergency::GENERAL;
  if (strcmp(s, "nordo") == 0) return Emergency::RADIO;
  if (strcmp(s, "unlawful") == 0) return Emergency::HIJACK;
  return Emergency::OTHER;  // lifeguard, minfuel, downed, reserved
}

}  // namespace sky_radar
}  // namespace esphome
