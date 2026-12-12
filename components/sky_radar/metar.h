#pragma once
// METAR from aviationweather.gov (JSON API) plus decoding of the raw report.

#include <ArduinoJson.h>

#include "types.h"

namespace esphome {
namespace sky_radar {

void metar_build_filter(JsonDocument &filter);

/// Parse the JSON array returned by https://aviationweather.gov/api/data/metar?ids=XXXX&format=json
bool parse_metar_json(JsonDocument &doc, Metar &out);

/// Decode wind, visibility, weather, clouds, temperature and QNH from a raw METAR string.
/// Fields already filled are overwritten. Also derives the flight category if `cat` is empty.
void decode_metar_raw(const char *raw, Metar &m);

/// The runway end with the strongest headwind for the reported wind, or -1 when calm / variable / unknown.
/// Optionally returns the head- and crosswind components (kt, crosswind positive from the right).
int runway_for_wind(const Airport &ap, const Metar &m, float *headwind = nullptr, float *crosswind = nullptr);

}  // namespace sky_radar
}  // namespace esphome
