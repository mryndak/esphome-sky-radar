#pragma once
// Airport data looked up at run time by ICAO code (aviationweather.gov airport API), used when the
// airport is changed from Home Assistant: name, IATA code, elevation, frequencies and runways.
// The API gives runway alignment (magnetic) and length but no threshold positions, so thresholds are
// synthesised around the aerodrome reference point - good enough for approach / departure detection.

#include <ArduinoJson.h>

#include <string>
#include <utility>
#include <vector>

#include "types.h"

namespace esphome {
namespace sky_radar {

using FrequencyList = std::vector<std::pair<std::string, std::string>>;

void airport_info_build_filter(JsonDocument &filter);

/// Fill `ap` and `freqs` from one element of the API answer. `magdec` is the magnetic declination
/// (degrees east positive) used to turn the magnetic alignment into a true heading.
bool parse_airport_info(JsonObject o, Airport &ap, FrequencyList &freqs, float magdec);

}  // namespace sky_radar
}  // namespace esphome
