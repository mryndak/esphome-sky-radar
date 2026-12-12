#pragma once
// NOTAM parsing and classification.
//
// Input format: a JSON array of objects with the field names of the ICAO API Data Service
// (id, location, Qcode, message, all, startdate, enddate). The same format can be produced by any
// proxy (e.g. a Home Assistant / Node-RED flow) and pointed to with `notam: url:`.
// An object wrapping the array in "notams", "items" or "data" is accepted too.

#include <ArduinoJson.h>

#include "types.h"

namespace esphome {
namespace sky_radar {

/// Filter for ONE element of the NOTAM array (use with for_each_array_element()).
void notam_build_filter(JsonDocument &filter);

/// Parse "2026-12-12T14:00:00.000Z" (also without millis or 'Z') to epoch seconds (UTC). 0 on failure.
int64_t parse_iso8601(const char *s);

/// Days-from-civil based timegm replacement (no timezone involvement).
int64_t make_epoch_utc(int year, int month, int day, int hour, int minute, int second);

/// Parse the Q) line of a full NOTAM text: fills qcode (if empty), area centre and radius.
bool parse_q_line(const char *all, Notam &n);

/// Decide category, severity and the Polish title from the Q-code and the text.
/// `airport_icao` is the monitored aerodrome; `single_runway` makes a runway closure critical.
void classify_notam(Notam &n, const char *airport_icao, bool single_runway);

/// Read one array element.
bool notam_from_json(JsonObject o, Notam &n);

/// Classify and decide whether to keep it: it must apply to `airport_icao`, or its Q) area must reach within
/// `range_km` of (lat, lon); FIR-wide ones only for closures, GNSS and military activity. Expired ones are dropped.
bool notam_relevant(Notam &n, const char *airport_icao, bool single_runway, double lat, double lon, float range_km,
                    int64_t now);

/// Add to the list; when full, replace the least important entry if this one is more important.
void notam_keep(std::vector<Notam> &list, const Notam &n, size_t max_count);

/// True if the NOTAM is in force at `now` (ignores a D) schedule, which is reported separately).
inline bool notam_active(const Notam &n, int64_t now) { return n.start <= now && now < n.end; }

}  // namespace sky_radar
}  // namespace esphome
