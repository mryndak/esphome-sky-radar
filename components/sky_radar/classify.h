#pragma once
// Deciding what an aircraft is: airliner, GA, helicopter, military ...

#include "types.h"

namespace esphome {
namespace sky_radar {

/// True for an airline-style ICAO flight id: 3 letters + a digit + up to 4 alphanumerics (LOT3AB, RYR5TP).
bool is_airline_callsign(const char *cs);

/// True when the callsign prefix belongs to a known military operator (RCH, PLF, NATO ...).
bool is_military_callsign(const char *cs);

/// True when the 24-bit ICAO address lies in a block allocated to military aircraft (e.g. US AE0000-AFFFFF).
bool is_military_hex(const char *hex);

/// Fighter, tanker or AWACS type: their presence suggests air-defence activity.
bool is_air_defence_type(const char *type);

/// Helicopter by ICAO type designator.
bool is_helicopter_type(const char *type);

/// Classify an ADS-B target. `category` is the emitter category ("A3"), `db_flags` the readsb dbFlags.
Kind classify_adsb(const char *callsign, const char *category, int db_flags, const char *type, const char *hex,
                   const char *reg);

/// Map an OGN aircraft type (0..15) to our kinds.
Kind classify_ogn(uint8_t ogn_type);

/// Map a squawk code to an emergency status.
Emergency emergency_from_squawk(uint16_t squawk);

/// Parse readsb "emergency" string ("none", "general", "lifeguard", "minfuel", "nordo", "unlawful", "downed").
Emergency emergency_from_string(const char *s);

}  // namespace sky_radar
}  // namespace esphome
