#pragma once
// Parser for readsb-style JSON ("ac" array), as served by adsb.lol, airplanes.live, adsb.fi
// and by a local readsb / tar1090 / dump1090-fa receiver (aircraft.json uses "aircraft" instead of "ac").

#include <ArduinoJson.h>

#include "types.h"

namespace esphome {
namespace sky_radar {

/// Filter for ONE element of the "ac" / "aircraft" array (use with for_each_array_element()).
void adsb_build_filter(JsonDocument &filter);

/// Convert one array element into an aircraft. Returns false for elements without a usable position,
/// positions older than `max_age_s` and ground vehicles. `now_ms` stamps seen_ms.
bool adsb_from_json(JsonObject o, Aircraft &a, uint32_t now_ms, float max_age_s = 60);

}  // namespace sky_radar
}  // namespace esphome
