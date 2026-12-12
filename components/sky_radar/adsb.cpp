#include "adsb.h"
#include "classify.h"

#include <cctype>
#include <cstdlib>

namespace esphome {
namespace sky_radar {

static const char *const ADSB_FIELDS[] = {
    "hex",       "flight",    "r",        "t",     "alt_baro", "alt_geom", "gs",       "track", "true_heading",
    "baro_rate", "geom_rate", "squawk",   "emergency", "category", "dbFlags", "lat",   "lon",      "seen_pos",
    "seen",      "lastPosition",
};

void adsb_build_filter(JsonDocument &filter) {
  filter.clear();
  for (const char *f : ADSB_FIELDS) filter[f] = true;
}

static void trim_into(char *dst, size_t n, const char *src) {
  dst[0] = 0;
  if (src == nullptr) return;
  while (*src == ' ') src++;
  size_t len = strlen(src);
  while (len > 0 && src[len - 1] == ' ') len--;
  if (len >= n) len = n - 1;
  memcpy(dst, src, len);
  dst[len] = 0;
}

bool adsb_from_json(JsonObject o, Aircraft &a, uint32_t now_ms, float max_age_s) {
  if (!o["lat"].is<float>() || !o["lon"].is<float>()) return false;
  float age = o["seen_pos"] | (o["seen"] | 0.0f);
  if (age > max_age_s) return false;

  a = Aircraft();
  a.source = Source::ADSB;
  const char *hex = o["hex"] | "";
  size_t i = 0;
  for (; hex[i] && i < sizeof(a.id) - 1; i++) a.id[i] = static_cast<char>(toupper(static_cast<unsigned char>(hex[i])));
  a.id[i] = 0;
  if (!a.id[0]) return false;
  trim_into(a.callsign, sizeof(a.callsign), o["flight"] | "");
  trim_into(a.reg, sizeof(a.reg), o["r"] | "");
  trim_into(a.type, sizeof(a.type), o["t"] | "");
  a.lat = o["lat"].as<double>();
  a.lon = o["lon"].as<double>();

  JsonVariant alt = o["alt_baro"];
  if (alt.is<const char *>()) {
    a.on_ground = strcmp(alt.as<const char *>(), "ground") == 0;
  } else if (alt.is<float>()) {
    a.alt_ft = alt.as<int32_t>();
  }
  if (a.alt_ft == ALT_UNKNOWN && o["alt_geom"].is<float>()) a.alt_ft = o["alt_geom"].as<int32_t>();

  if (o["gs"].is<float>()) a.gs_kt = o["gs"].as<float>();
  if (o["track"].is<float>())
    a.track = o["track"].as<float>();
  else if (o["true_heading"].is<float>())
    a.track = o["true_heading"].as<float>();
  if (o["baro_rate"].is<float>()) {
    a.vs_fpm = static_cast<int16_t>(o["baro_rate"].as<int>());
    a.has_vs = true;
  } else if (o["geom_rate"].is<float>()) {
    a.vs_fpm = static_cast<int16_t>(o["geom_rate"].as<int>());
    a.has_vs = true;
  }
  const char *sq = o["squawk"] | "";
  if (sq[0]) {
    a.squawk = static_cast<uint16_t>(atoi(sq));
    a.has_squawk = true;
  }
  a.emergency = emergency_from_string(o["emergency"] | "none");
  if (a.emergency == Emergency::NONE && a.has_squawk) a.emergency = emergency_from_squawk(a.squawk);

  int flags = o["dbFlags"] | 0;
  a.kind = classify_adsb(a.callsign, o["category"] | "", flags, a.type, a.id, a.reg);
  if (a.kind == Kind::GROUND) return false;
  a.military = a.kind == Kind::MILITARY;
  a.military_alert_type = a.military && is_air_defence_type(a.type);
  uint32_t age_ms = static_cast<uint32_t>(age * 1000.0f);
  a.seen_ms = now_ms > age_ms ? now_ms - age_ms : 0;
  return true;
}

}  // namespace sky_radar
}  // namespace esphome
