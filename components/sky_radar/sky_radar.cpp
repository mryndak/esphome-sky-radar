#include "sky_radar.h"

#include <cmath>
#include <cstdio>
#include <algorithm>
#include <esp_heap_caps.h>
#include <cctype>
#include <cstring>

#include "esphome/core/application.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "esphome/components/network/util.h"

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/netdb.h>
#include <lwip/sockets.h>

#include "adsb.h"
#include "geo.h"
#include "http_get.h"
#include "json_stream.h"
#include "layout.h"
#include "metar.h"
#include "notam.h"
#include "ogn.h"

namespace esphome {
namespace sky_radar {

struct SavedSettings {
  uint32_t magic;
  double lat, lon;
  float range;
  char icao[5];
} __attribute__((packed));
static const uint32_t SETTINGS_MAGIC = 0x534B5901;

struct SavedKey {
  uint32_t magic;
  char key[96];
} __attribute__((packed));
static const uint32_t KEY_MAGIC = 0x534B4B01;

static const char *const TAG = "sky_radar";
static const char *const VERSION = "1.0.0";
static const float RANGE_STEPS[] = {10, 25, 40, 60, 100};
static const float BRIGHTNESS_STEPS[] = {1.0f, 0.6f, 0.25f, 0.05f};
static const size_t MAX_NOTAMS = 20;
static const uint32_t ROUTE_MAX_AGE_MS = 6 * 3600 * 1000;

// ------------------------------------------------------------------ configuration

void SkyRadar::set_range_km(float km) {
  if (km < 2) km = 2;
  if (km > 250) km = 250;
  bool changed = std::fabs(km - range_km_) > 0.01f;
  range_km_ = km;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    traffic_.set_range_km(km);
  }
  if (changed) {
    ogn_reconnect_ = true;
    if (prefs_ready_) save_settings_();
  }
}

void SkyRadar::save_settings_() {
  SavedSettings s{};
  s.magic = SETTINGS_MAGIC;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    s.lat = home_lat_;
    s.lon = home_lon_;
    s.range = range_km_;
    std::string icao = pending_airport_.empty() ? airport_.icao : pending_airport_;
    strncpy(s.icao, icao.c_str(), 4);
  }
  pref_.save(&s);
}

void SkyRadar::apply_location_locked_(double lat, double lon) {
  home_lat_ = lat;
  home_lon_ = lon;
  traffic_.set_home(lat, lon);
  traffic_.clear();
  notams_.clear();  // relevance depends on the position
  notam_force_ = true;
  zones_.clear();
  selected_id_[0] = 0;
}

void SkyRadar::set_location(double lat, double lon) {
  if (std::isnan(lat) || std::isnan(lon) || lat < -90 || lat > 90 || lon < -180 || lon > 180) {
    ESP_LOGW(TAG, "Invalid location %f, %f", lat, lon);
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (std::fabs(lat - home_lat_) < 1e-5 && std::fabs(lon - home_lon_) < 1e-5) return;
    apply_location_locked_(lat, lon);
  }
  ESP_LOGI(TAG, "New location %.4f, %.4f", lat, lon);
  ogn_reconnect_ = true;
  refresh_requested_ = true;
  save_settings_();
  show_toast("Nowa lokalizacja");
}

void SkyRadar::set_airport_icao(const std::string &icao_in) {
  std::string icao;
  for (char c : icao_in)
    if (isalnum(static_cast<unsigned char>(c))) icao += static_cast<char>(toupper(static_cast<unsigned char>(c)));
  if (icao.size() != 4) {
    ESP_LOGW(TAG, "Invalid ICAO code '%s'", icao_in.c_str());
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (icao == airport_.icao && pending_airport_.empty()) return;
    if (icao == yaml_airport_.icao) {
      // Back to the configured airport: use its surveyed runways.
      airport_ = yaml_airport_;
      frequencies_ = yaml_frequencies_;
      pending_airport_.clear();
      metar_ = Metar();
      notams_.clear();
      notam_force_ = true;
      airport_changed_ = true;
    } else {
      pending_airport_ = icao;
    }
  }
  airport_lookup_error_.clear();
  refresh_requested_ = true;
  save_settings_();
  show_toast("Lotnisko " + icao);
}

void SkyRadar::reset_settings() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    apply_location_locked_(yaml_lat_, yaml_lon_);
    airport_ = yaml_airport_;
    frequencies_ = yaml_frequencies_;
    pending_airport_.clear();
    metar_ = Metar();
    airport_changed_ = true;
  }
  set_range_km(yaml_range_);
  SavedSettings s{};
  pref_.save(&s);  // magic 0: nothing saved
  set_notam_api_key("");
  ogn_reconnect_ = true;
  refresh_requested_ = true;
  show_toast("Ustawienia z YAML");
}

void SkyRadar::set_notam_api_key(const std::string &key_in) {
  std::string key;
  for (char c : key_in)
    if (!isspace(static_cast<unsigned char>(c))) key += c;
  if (key.size() >= sizeof(SavedKey::key)) {
    ESP_LOGW(TAG, "NOTAM API key too long");
    return;
  }
  if (!key.empty() && key.find_first_not_of('*') == std::string::npos) return;  // the mask sent back unchanged
  {
    std::lock_guard<std::mutex> lock(mutex_);
    notam_api_key_ = key.empty() ? yaml_notam_key_ : key;
    notam_enabled_ = !key.empty() || yaml_notam_enabled_;
    feeds_.notam_enabled = notam_enabled_;
    feeds_.notam_failures = 0;
    if (!notam_enabled_) notams_.clear();
    notam_force_ = notam_enabled_.load();
  }
  SavedKey s{};
  s.magic = KEY_MAGIC;
  strncpy(s.key, key.c_str(), sizeof(s.key) - 1);
  key_pref_.save(&s);
  ESP_LOGI(TAG, "NOTAM API key %s", key.empty() ? "cleared (YAML key in use)" : "set from Home Assistant");
  refresh_requested_ = true;
  show_toast(key.empty() ? "Klucz NOTAM usunięty" : "Klucz NOTAM zapisany");
}

std::string SkyRadar::notam_api_key_masked() {
  std::lock_guard<std::mutex> lock(mutex_);
  return notam_api_key_.empty() ? "" : "********";
}

std::string SkyRadar::get_airport_icao() {
  std::lock_guard<std::mutex> lock(mutex_);
  return pending_airport_.empty() ? airport_.icao : pending_airport_;
}

std::string SkyRadar::get_airport_name() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!pending_airport_.empty()) return airport_lookup_error_.empty() ? "szukam " + pending_airport_ : airport_lookup_error_;
  return airport_.name;
}

void SkyRadar::fetch_airport_(const std::string &icao) {
  HttpGet http("https://aviationweather.gov/api/data/airport?ids=" + icao + "&format=json");
  int status = http.open();
  Airport ap;
  FrequencyList freqs;
  bool ok = false;
  if (status == 200) {
    JsonDocument filter, doc;
    airport_info_build_filter(filter);
    for_each_array_element(http, doc, filter, [&](JsonObject o) {
      if (!ok) ok = parse_airport_info(o, ap, freqs, magdec_);
    }, 1);
  }
  std::lock_guard<std::mutex> lock(mutex_);
  if (pending_airport_ != icao) return;  // changed again meanwhile
  if (!ok) {
    ESP_LOGW(TAG, "Airport %s not found (HTTP %d)", icao.c_str(), status);
    airport_lookup_error_ = status == 200 ? "nie znaleziono " + icao : "błąd pobierania " + icao;
    if (status == 200) pending_airport_.clear();
    return;
  }
  ESP_LOGI(TAG, "Airport %s (%s), %u runway ends", ap.icao.c_str(), ap.name.c_str(),
           static_cast<unsigned>(ap.runway_ends.size()));
  airport_ = ap;
  frequencies_ = freqs;
  pending_airport_.clear();
  metar_ = Metar();
  notams_.clear();
  airport_changed_ = true;
}

void SkyRadar::add_runway(const std::string &name_a, double lat_a, double lon_a, const std::string &name_b, double lat_b,
                          double lon_b) {
  airport_.runway_ends.push_back({name_a, lat_a, lon_a, 0});
  airport_.runway_ends.push_back({name_b, lat_b, lon_b, 0});
  airport_.finalize();
}

// ------------------------------------------------------------------ component

void SkyRadar::setup() {
  airport_.finalize();
  yaml_airport_ = airport_;
  yaml_frequencies_ = frequencies_;
  yaml_lat_ = home_lat_;
  yaml_lon_ = home_lon_;
  yaml_range_ = range_km_;
  pref_ = global_preferences->make_preference<SavedSettings>(fnv1_hash("sky_radar_settings"));
  prefs_ready_ = true;
  SavedSettings saved{};
  if (pref_.load(&saved) && saved.magic == SETTINGS_MAGIC) {
    ESP_LOGI(TAG, "Using settings saved from Home Assistant: %.4f, %.4f, %.0f km, %s", saved.lat, saved.lon,
             saved.range, saved.icao);
    home_lat_ = saved.lat;
    home_lon_ = saved.lon;
    range_km_ = saved.range;
    saved.icao[4] = 0;
    if (saved.icao[0] && airport_.icao != saved.icao) pending_airport_ = saved.icao;
  }
  yaml_notam_enabled_ = notam_enabled_;
  yaml_notam_key_ = notam_api_key_;
  notam_ts_pref_ = global_preferences->make_preference<int64_t>(fnv1_hash("sky_radar_notam_ts"));
  if (!notam_ts_pref_.load(&last_notam_epoch_)) last_notam_epoch_ = 0;
  key_pref_ = global_preferences->make_preference<SavedKey>(fnv1_hash("sky_radar_notam_key"));
  SavedKey saved_key{};
  if (key_pref_.load(&saved_key) && saved_key.magic == KEY_MAGIC) {
    saved_key.key[sizeof(saved_key.key) - 1] = 0;
    if (saved_key.key[0]) {
      ESP_LOGI(TAG, "Using NOTAM API key set from Home Assistant");
      notam_api_key_ = saved_key.key;
      notam_enabled_ = true;
    }
  }
  traffic_.set_home(home_lat_, home_lon_);
  traffic_.set_range_km(range_km_);
  traffic_.set_airport(&airport_);
  feeds_.adsb_enabled = adsb_enabled_;
  feeds_.ogn_enabled = ogn_enabled_;
  feeds_.notam_enabled = notam_enabled_;
  movement_log_.reserve(6);
#ifdef USE_TOUCHSCREEN
  if (touchscreen_ != nullptr) touchscreen_->register_listener(this);
#endif
  // Network work runs on core 0, away from the ESPHome loop (core 1).
  xTaskCreatePinnedToCore(net_task_trampoline_, "radar_net", 10240, this, 1, nullptr, 0);
  if (ogn_enabled_) xTaskCreatePinnedToCore(ogn_task_trampoline_, "radar_ogn", 4608, this, 1, nullptr, 0);
}

void SkyRadar::dump_config() {
  ESP_LOGCONFIG(TAG, "Sky radar %s", VERSION);
  ESP_LOGCONFIG(TAG, "  Home: %.4f, %.4f  range %.0f km", home_lat_, home_lon_, range_km_);
  ESP_LOGCONFIG(TAG, "  Airport: %s (%s) elev %d ft, %u runway ends", airport_.icao.c_str(), airport_.iata.c_str(),
                static_cast<int>(airport_.elevation_ft), static_cast<unsigned>(airport_.runway_ends.size()));
  ESP_LOGCONFIG(TAG, "  ADS-B: %s every %u s", adsb_enabled_ ? "on" : "off", static_cast<unsigned>(adsb_interval_ms_ / 1000));
  ESP_LOGCONFIG(TAG, "  OGN: %s %s:%u", ogn_enabled_ ? "on" : "off", ogn_host_.c_str(), ogn_port_);
  ESP_LOGCONFIG(TAG, "  METAR: %s, NOTAM: %s, routes: %s", metar_enabled_ ? "on" : "off",
                notam_enabled_ ? "on" : "off", routes_enabled_ ? "on" : "off");
#ifdef USE_TOUCHSCREEN
  ESP_LOGCONFIG(TAG, "  Touchscreen: %s", touchscreen_ ? "yes" : "no");
#endif
}

void SkyRadar::loop() {
  const uint32_t now = millis();
  if (touch_active_) {
    Gesture g = gestures_.poll(now);
    if (g.type != GestureType::NONE) handle_gesture_(g);
  }
  if (now - last_process_ms_ >= 1000) {
    last_process_ms_ = now;
    process_();
  }
  if (display_ != nullptr) {
    const bool animate = sweep_ && screen_ == SCREEN_RADAR;
    const uint32_t frame = animate ? sweep_frame_ms_ : 1000;
    if (redraw_requested_.exchange(false) || now - last_frame_ms_ >= frame) {
      last_frame_ms_ = now;
      const uint32_t t0 = micros();
      display_->update();
      frame_us_sum_ += micros() - t0;
      if (++frame_count_ >= 50) {
        ESP_LOGV(TAG, "Display frame: %u ms average, free heap %u B, largest block %u B",
                 static_cast<unsigned>(frame_us_sum_ / frame_count_ / 1000),
                 static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_8BIT)),
                 static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)));
        frame_us_sum_ = 0;
        frame_count_ = 0;
      }
    }
  }
  if (auto_cycle_ && now - last_cycle_ms_ >= 15000 && !touch_active_) {
    last_cycle_ms_ = now;
    // Cycle the overview screens only.
    static const uint8_t ORDER[] = {SCREEN_RADAR, SCREEN_LIST, SCREEN_AIRPORT};
    uint8_t next = SCREEN_RADAR;
    for (size_t i = 0; i < sizeof(ORDER); i++)
      if (ORDER[i] == screen_) next = ORDER[(i + 1) % sizeof(ORDER)];
    screen_ = next;
  }
}

int64_t SkyRadar::epoch_now_() const {
  if (time_ == nullptr) return 0;
  ESPTime t = time_->now();
  return t.is_valid() ? static_cast<int64_t>(t.timestamp) : 0;
}

void SkyRadar::process_() {
  const uint32_t now_ms = millis();
  const int64_t now = epoch_now_();
  std::vector<Movement> moves;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    traffic_.tick(now_ms, now, moves, &routes_);
    routes_.expire(now_ms, ROUTE_MAX_AGE_MS);
    feeds_.ogn_connected = ogn_connected_;
    build_alerts(alerts_, traffic_.visible(), now > 0 ? notams_ : std::vector<Notam>{}, airport_, feeds_, now,
                 alert_opt_, now > 0 ? &zones_ : nullptr);
    airport_state_ = now > 0 ? airport_state(notams_, airport_, now, 24 * 3600) : AirportState();
  }
  ensure_selection_();
  if (airport_changed_.exchange(false)) {
    movement_log_.clear();
    landings_today_ = takeoffs_today_ = 0;
  }

  // Daily counters (local midnight).
  if (time_ != nullptr && now > 0) {
    ESPTime t = time_->now();
    if (t.day_of_year != today_yday_) {
      today_yday_ = t.day_of_year;
      landings_today_ = takeoffs_today_ = 0;
    }
  }
  for (const Movement &m : moves) {
    if (m.type == MovementType::LANDING) landings_today_++;
    if (m.type == MovementType::TAKEOFF) takeoffs_today_++;
    movement_log_.insert(movement_log_.begin(), m);
    if (movement_log_.size() > 6) movement_log_.pop_back();
    const char *type = m.type == MovementType::LANDING ? "landing" : m.type == MovementType::TAKEOFF ? "takeoff" : "go_around";
    ESP_LOGI(TAG, "Movement: %s %s RWY %s %s", type, m.callsign, m.runway, m.other_end);
    movement_callbacks_.call(std::string(type), std::string(m.callsign), std::string(m.runway),
                             std::string(m.other_end));
  }
  for (const Alert &a : alerts_.take_new()) {
    ESP_LOGW(TAG, "Alert [%s] %s: %s", severity_name(a.severity), a.title.c_str(), a.text.c_str());
    alert_callbacks_.call(std::string(severity_name(a.severity)), a.title, a.text, a.key);
  }
}

void SkyRadar::ensure_selection_() {
  std::lock_guard<std::mutex> lock(mutex_);
  const auto &vis = traffic_.visible();
  if (vis.empty()) {
    selected_id_[0] = 0;
    return;
  }
  if (selected_id_[0] && traffic_.find_visible(selected_id_) != nullptr) return;
  copy_str(selected_id_, vis.front().id);  // nearest
}

const Aircraft *SkyRadar::selected_locked_() const {
  if (!selected_id_[0]) return nullptr;
  return traffic_.find_visible(selected_id_);
}

// ------------------------------------------------------------------ network

void SkyRadar::net_task_trampoline_(void *arg) { static_cast<SkyRadar *>(arg)->net_task_(); }
void SkyRadar::ogn_task_trampoline_(void *arg) { static_cast<SkyRadar *>(arg)->ogn_task_(); }

std::string SkyRadar::expand_url_(const std::string &tpl, const char *callsign) const {
  std::lock_guard<std::mutex> lock(mutex_);
  std::string out;
  out.reserve(tpl.size() + 32);
  char num[24];
  for (size_t i = 0; i < tpl.size(); i++) {
    if (tpl[i] != '{') {
      out += tpl[i];
      continue;
    }
    size_t end = tpl.find('}', i);
    if (end == std::string::npos) {
      out += tpl.substr(i);
      break;
    }
    std::string key = tpl.substr(i + 1, end - i - 1);
    if (key == "lat") {
      snprintf(num, sizeof(num), "%.4f", home_lat_);
      out += num;
    } else if (key == "lon") {
      snprintf(num, sizeof(num), "%.4f", home_lon_);
      out += num;
    } else if (key == "radius") {  // nautical miles, with a margin
      snprintf(num, sizeof(num), "%d", static_cast<int>(std::ceil(range_km_ / NM_KM)) + 5);
      out += num;
    } else if (key == "radius_km") {
      snprintf(num, sizeof(num), "%d", static_cast<int>(std::ceil(range_km_)) + 10);
      out += num;
    } else if (key == "icao") {
      out += airport_.icao;
    } else if (key == "api_key") {
      out += notam_api_key_;
    } else if (key == "locations") {
      // The watched airport (may change at run time) plus extra locations, e.g. the FIR.
      out += airport_.icao;
      if (!notam_locations_.empty() && notam_locations_ != airport_.icao) out += "," + notam_locations_;
    } else if (key == "callsign") {
      out += callsign;
    } else {
      out += "{" + key + "}";
    }
    i = end;
  }
  return out;
}

void SkyRadar::net_task_() {
  uint32_t last_adsb = 0, last_route = 0, last_airport_try = 0, last_airspace = 0;
  bool first_airspace = true;
  bool first_metar = true, first_notam = true;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(250));
    if (!network::is_connected()) continue;
    const uint32_t now = millis();
    const bool refresh = refresh_requested_.exchange(false);
    std::string pending;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      pending = pending_airport_;
    }
    if (!pending.empty() && (refresh || now - last_airport_try >= 60000 || last_airport_try == 0)) {
      last_airport_try = now;
      fetch_airport_(pending);
      first_metar = true;
      notam_force_ = true;
    }

    if (adsb_enabled_ && (last_adsb == 0 || now - last_adsb >= adsb_interval_ms_ || refresh)) {
      last_adsb = now;
      fetch_adsb_();
    }
    if (metar_enabled_ && (first_metar || millis() - metar_fetched_ms_ >= metar_interval_ms_ || refresh)) {
      first_metar = false;
      metar_fetched_ms_ = millis();
      fetch_metar_();
    }
    // NOTAMs need the clock (validity times). Paid / limited APIs (ICAO: 100 free calls): the time of the
    // last call is kept in flash, so restarts and refresh taps do not use up calls.
    const int64_t epoch = epoch_now_();
    if (notam_enabled_ && epoch > 0) {
      const int64_t since = epoch - last_notam_epoch_;
      const int64_t interval_s = notam_interval_ms_ / 1000;
      const bool due = since >= interval_s || since < 0;
      const bool boot = first_notam && since >= 1800;
      const bool tapped = refresh && since >= 1800;
      if (due || boot || tapped || notam_force_.exchange(false)) {
        last_notam_epoch_ = epoch;
        notam_ts_pref_.save(&last_notam_epoch_);
        notam_fetched_ms_ = millis();
        fetch_notams_();
      }
      first_notam = false;
    }
    if (airspace_enabled_ && epoch_now_() > 0 &&
        (first_airspace || millis() - last_airspace >= airspace_interval_ms_ || refresh)) {
      first_airspace = false;
      last_airspace = millis();
      fetch_airspace_();
    }
    if (routes_enabled_ && millis() - last_route >= 3000) {
      last_route = millis();
      fetch_one_route_();
    }
  }
}

void SkyRadar::fetch_adsb_() {
  const std::string url = expand_url_(adsb_url_);
  HttpGet http(url);
  int status = http.open();
  std::vector<Aircraft> snap;
  snap.reserve(48);
  if (status == 200) {
    JsonDocument filter, doc;
    adsb_build_filter(filter);
    const uint32_t now = millis();
    int n = for_each_array_element(http, doc, filter, [&](JsonObject o) {
      Aircraft a;
      if (adsb_from_json(o, a, now)) snap.push_back(a);
    }, 200);
    if (n < 0) status = -2;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  feeds_.adsb_last_status = status;
  if (status == 200) {
    feeds_.adsb_failures = 0;
    traffic_.merge_adsb(snap);
    adsb_ok_ = true;
    last_adsb_ok_ms_ = millis();
    ESP_LOGD(TAG, "ADS-B: %u aircraft", static_cast<unsigned>(snap.size()));
  } else {
    feeds_.adsb_failures++;
    adsb_ok_ = feeds_.adsb_failures < 3;
    ESP_LOGW(TAG, "ADS-B request failed: %d", status);
  }
}

void SkyRadar::fetch_airspace_() {
  HttpGet http(airspace_url_, 20000);
  int status = http.open();
  if (status != 200) {
    ESP_LOGW(TAG, "Airspace use plan request failed: %d", status);
    return;
  }
  double lat, lon;
  float range;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    lat = home_lat_;
    lon = home_lon_;
    range = range_km_;
  }
  const int64_t now = epoch_now_();
  JsonDocument filter, doc;
  airspace_build_filter(filter);
  std::vector<Zone> list;
  int n = for_each_array_element(http, doc, filter, [&](JsonObject o) {
    Zone z;
    if (parse_zone(o, lat, lon, std::max(range, 25.0f) + 15.0, now, z)) list.push_back(z);
  }, 400);
  if (n < 0) {
    ESP_LOGW(TAG, "Airspace use plan: invalid JSON");
    return;
  }
  // Over home first, then active, then by distance; keep 16.
  std::sort(list.begin(), list.end(), [now](const Zone &a, const Zone &b) {
    if (a.inside != b.inside) return a.inside;
    const bool aa = zone_active(a, now), ba = zone_active(b, now);
    if (aa != ba) return aa;
    return a.dist_km < b.dist_km;
  });
  if (list.size() > 16) list.resize(16);
  ESP_LOGI(TAG, "Airspace: %d zones in the plan, %u nearby", n, static_cast<unsigned>(list.size()));
  std::lock_guard<std::mutex> lock(mutex_);
  zones_ = std::move(list);
}

int SkyRadar::zone_count(bool active_only) {
  std::lock_guard<std::mutex> lock(mutex_);
  const int64_t now = epoch_now_();
  int c = 0;
  for (const Zone &z : zones_)
    if (!active_only || zone_active(z, now)) c++;
  return c;
}

std::string SkyRadar::zones_text() {
  std::lock_guard<std::mutex> lock(mutex_);
  const int64_t now = epoch_now_();
  std::string s;
  for (const Zone &z : zones_) {
    if (!zone_active(z, now)) continue;
    char b[48];
    snprintf(b, sizeof(b), "%s%s %s-%s", z.designator, z.inside ? " (nad Tobą)" : "", z.lower, z.upper);
    if (s.size() + strlen(b) > 240) break;
    s += (s.empty() ? "" : ", ") + std::string(b);
  }
  return s.empty() ? "brak" : s;
}

void SkyRadar::fetch_metar_() {
  HttpGet http(expand_url_(metar_url_));
  int status = http.open();
  if (status != 200) {
    ESP_LOGW(TAG, "METAR request failed: %d", status);
    return;
  }
  JsonDocument filter, doc;
  metar_build_filter(filter);
  if (deserializeJson(doc, http, DeserializationOption::Filter(filter))) {
    ESP_LOGW(TAG, "METAR: invalid JSON");
    return;
  }
  Metar m;
  if (!parse_metar_json(doc, m)) return;
  std::lock_guard<std::mutex> lock(mutex_);
  metar_ = m;
  ESP_LOGD(TAG, "METAR: %s", m.raw);
}

void SkyRadar::fetch_notams_() {
  HttpGet http(expand_url_(notam_url_), 20000);
  int status = http.open();
  std::vector<Notam> list;
  int n = -1;
  if (status == 200) {
    JsonDocument filter, doc;
    notam_build_filter(filter);
    const int64_t now = epoch_now_();
    std::string icao;
    bool single_runway;
    double lat, lon;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      icao = airport_.icao;
      single_runway = airport_.runway_ends.size() <= 2;
      lat = home_lat_;
      lon = home_lon_;
    }
    n = for_each_array_element(http, doc, filter, [&](JsonObject o) {
      Notam x;
      if (notam_from_json(o, x) && notam_relevant(x, icao.c_str(), single_runway, lat, lon, range_km_ + 25, now))
        notam_keep(list, x, MAX_NOTAMS);
    }, 2000);
  }
  std::lock_guard<std::mutex> lock(mutex_);
  feeds_.notam_last_status = status;
  if (status == 200 && n >= 0) {
    feeds_.notam_failures = 0;
    notams_.swap(list);
    ESP_LOGI(TAG, "NOTAM: %d received, %u relevant", n, static_cast<unsigned>(notams_.size()));
  } else {
    feeds_.notam_failures++;
    ESP_LOGW(TAG, "NOTAM request failed: %d", status);
  }
}

void SkyRadar::fetch_one_route_() {
  // The selected aircraft first, then the nearest airliners without a cached route.
  char callsign[10] = "";
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const Aircraft *sel = selected_locked_();
    auto wants = [&](const Aircraft &a) {
      return a.kind == Kind::AIRLINE && a.callsign[0] && routes_.find(a.callsign) == nullptr;
    };
    if (sel != nullptr && wants(*sel)) {
      copy_str(callsign, sel->callsign);
    } else {
      for (const Aircraft &a : traffic_.visible()) {
        if (wants(a)) {
          copy_str(callsign, a.callsign);
          break;
        }
      }
    }
  }
  if (!callsign[0]) return;
  HttpGet http(expand_url_(routes_url_, callsign));
  int status = http.open();
  RouteInfo r;
  copy_str(r.callsign, callsign);
  if (status == 200 || status == 404) {
    JsonDocument filter, doc;
    route_build_filter(filter);
    if (status == 200 && !deserializeJson(doc, http, DeserializationOption::Filter(filter)))
      parse_adsbdb_route(doc, callsign, r);
  } else {
    ESP_LOGD(TAG, "Route lookup for %s failed: %d", callsign, status);
    return;  // try again later
  }
  r.fetched_ms = millis();
  std::lock_guard<std::mutex> lock(mutex_);
  routes_.put(r);
}

void SkyRadar::ogn_task_() {
  char line[256];
  size_t len = 0;
  char buf[512];
  uint32_t down_since = millis();
  for (;;) {
    ogn_connected_ = false;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      feeds_.ogn_down_ms = millis() - down_since;
    }
    vTaskDelay(pdMS_TO_TICKS(5000));
    if (!network::is_connected()) continue;

    struct addrinfo hints = {};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo *res = nullptr;
    char port[8];
    snprintf(port, sizeof(port), "%u", ogn_port_);
    if (lwip_getaddrinfo(ogn_host_.c_str(), port, &hints, &res) != 0 || res == nullptr) {
      ESP_LOGW(TAG, "OGN: cannot resolve %s", ogn_host_.c_str());
      continue;
    }
    int sock = lwip_socket(res->ai_family, res->ai_socktype, 0);
    if (sock < 0) {
      lwip_freeaddrinfo(res);
      continue;
    }
    struct timeval tv = {30, 0};
    lwip_setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    lwip_setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    int rc = lwip_connect(sock, res->ai_addr, res->ai_addrlen);
    lwip_freeaddrinfo(res);
    if (rc != 0) {
      ESP_LOGW(TAG, "OGN: connect failed");
      lwip_close(sock);
      continue;
    }
    char login[160];
    {
      std::lock_guard<std::mutex> lock(mutex_);
      ogn_login_line(login, sizeof(login), home_lat_, home_lon_, static_cast<int>(range_km_) + 10, VERSION);
    }
    lwip_send(sock, login, strlen(login), 0);
    ESP_LOGI(TAG, "OGN: connected to %s", ogn_host_.c_str());
    ogn_connected_ = true;
    ogn_reconnect_ = false;
    len = 0;
    uint32_t last_rx = millis();
    while (!ogn_reconnect_) {
      int n = lwip_recv(sock, buf, sizeof(buf), 0);
      if (n <= 0) {
        // Timeout: the server sends a keep-alive comment every ~20 s, so 60 s of silence means trouble.
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK) && millis() - last_rx < 60000) continue;
        break;
      }
      last_rx = millis();
      down_since = millis();
      for (int i = 0; i < n; i++) {
        char c = buf[i];
        if (c == '\n' || c == '\r') {
          if (len == 0) continue;
          line[len] = 0;
          len = 0;
          Aircraft a;
          if (parse_ogn_line(line, a, millis()) == OgnResult::OK) {
            std::lock_guard<std::mutex> lock(mutex_);
            traffic_.update_ogn(a);
          }
        } else if (len < sizeof(line) - 1) {
          line[len++] = c;
        }
      }
    }
    lwip_close(sock);
    ESP_LOGW(TAG, "OGN: disconnected");
  }
}

// ------------------------------------------------------------------ touch

#ifdef USE_TOUCHSCREEN
// A raw reading of (0, 0) means the touch controller's data line reads all zeros (e.g. the display's
// SDO/MISO holding the shared line low): it is not a finger, ignore it so it cannot block all gestures.
static bool bogus_touch(const touchscreen::TouchPoint &tp) { return tp.x_raw == 0 && tp.y_raw == 0; }

void SkyRadar::touch(touchscreen::TouchPoint tp) {
  if (bogus_touch(tp)) {
    if (!bogus_warned_) {
      ESP_LOGW(TAG, "Touch controller reads only zeros: disconnect the display's SDO(MISO) wire, check T_DO/T_CS");
      bogus_warned_ = true;
    }
    return;
  }
  touch_down(tp.x, tp.y);
}
void SkyRadar::update(const touchscreen::TouchPoints_t &tpoints) {
  if (!tpoints.empty() && !bogus_touch(tpoints[0]) && touch_active_) touch_move(tpoints[0].x, tpoints[0].y);
}
void SkyRadar::release() { touch_up(); }
#endif

void SkyRadar::touch_down(int x, int y) {
  touch_active_ = true;
  gestures_.down(x, y, millis());
}

void SkyRadar::touch_move(int x, int y) { gestures_.move(x, y, millis()); }

void SkyRadar::touch_up() {
  touch_active_ = false;
  Gesture g = gestures_.up(millis());
  if (g.type != GestureType::NONE) handle_gesture_(g);
}

void SkyRadar::handle_gesture_(const Gesture &g) {
  last_cycle_ms_ = millis();  // pause auto-cycling while the user is interacting
  redraw_requested_ = true;
  switch (g.type) {
    case GestureType::SWIPE_LEFT:
      next_screen();
      return;
    case GestureType::SWIPE_RIGHT:
      prev_screen();
      return;
    case GestureType::LONG_PRESS:
      cycle_brightness();
      return;
    default:
      break;
  }

  // Status bar: centre = range, right = alerts.
  if (g.type == GestureType::TAP && g.y < layout::STATUS_H + 4) {
    if (g.x >= layout::STATUS_ALERT_X0)
      set_screen(SCREEN_ALERTS);
    else if (g.x >= layout::STATUS_RANGE_X0 && g.x <= layout::STATUS_RANGE_X1)
      cycle_range();
    return;
  }
  // Banner: open the alert list.
  if (g.type == GestureType::TAP && banner_visible_() && g.y >= layout::BANNER_Y &&
      g.y < layout::BANNER_Y + layout::BANNER_H) {
    set_screen(SCREEN_ALERTS);
    return;
  }

  switch (screen_) {
    case SCREEN_RADAR:
      if (g.type == GestureType::SWIPE_UP) {  // zoom in
        for (int i = static_cast<int>(sizeof(RANGE_STEPS) / sizeof(RANGE_STEPS[0])) - 1; i >= 0; i--)
          if (RANGE_STEPS[i] < range_km_ - 0.5f) {
            set_range_km(RANGE_STEPS[i]);
            break;
          }
        char t[24];
        snprintf(t, sizeof(t), "Zasięg %.0f km", range_km_);
        show_toast(t);
      } else if (g.type == GestureType::SWIPE_DOWN) {  // zoom out
        for (float s : RANGE_STEPS)
          if (s > range_km_ + 0.5f) {
            set_range_km(s);
            break;
          }
        char t[24];
        snprintf(t, sizeof(t), "Zasięg %.0f km", range_km_);
        show_toast(t);
      } else if (g.type == GestureType::TAP) {
        if (g.y >= layout::PANEL_Y) {
          set_screen(SCREEN_DETAILS);
          return;
        }
        std::lock_guard<std::mutex> lock(mutex_);
        int i = radar_hit(traffic_.visible(), home_lat_, home_lon_, range_km_, g.x, g.y);
        if (i >= 0) copy_str(selected_id_, traffic_.visible()[i].id);
      }
      break;
    case SCREEN_LIST: {
      std::lock_guard<std::mutex> lock(mutex_);
      const int count = traffic_.count_visible();
      if (g.type == GestureType::SWIPE_UP) {
        list_scroll_ = std::min(list_scroll_ + layout::LIST_ROWS - 1, std::max(0, count - layout::LIST_ROWS));
      } else if (g.type == GestureType::SWIPE_DOWN) {
        list_scroll_ = std::max(0, list_scroll_ - (layout::LIST_ROWS - 1));
      } else if (g.type == GestureType::TAP) {
        int i = list_row_hit(g.y, list_scroll_, count);
        if (i >= 0) {
          copy_str(selected_id_, traffic_.visible()[i].id);
          screen_ = SCREEN_DETAILS;
        }
      }
      break;
    }
    case SCREEN_DETAILS:
      if (g.type == GestureType::TAP || g.type == GestureType::SWIPE_UP)
        select_next();
      else if (g.type == GestureType::SWIPE_DOWN)
        select_prev();
      break;
    case SCREEN_AIRPORT:
      if (g.type == GestureType::TAP) {
        refresh();
        show_toast("Odświeżam METAR/NOTAM");
      }
      break;
    case SCREEN_ALERTS: {
      const int count = static_cast<int>(alerts_.items().size());
      if (g.type == GestureType::SWIPE_UP) {
        alert_scroll_ = std::min(alert_scroll_ + 1, std::max(0, count - layout::ALERT_VISIBLE));
      } else if (g.type == GestureType::SWIPE_DOWN) {
        alert_scroll_ = std::max(0, alert_scroll_ - 1);
      } else if (g.type == GestureType::TAP) {
        ack_alerts();
        show_toast("Alerty potwierdzone");
      }
      break;
    }
    default:
      break;
  }
}

// ------------------------------------------------------------------ actions

const char *SkyRadar::screen_title(int s) {
  switch (s) {
    case SCREEN_RADAR:
      return "Radar";
    case SCREEN_LIST:
      return "Lista";
    case SCREEN_DETAILS:
      return "Szczegóły";
    case SCREEN_AIRPORT:
      return "Lotnisko";
    case SCREEN_ALERTS:
      return "Alerty";
    default:
      return "";
  }
}

std::string SkyRadar::get_screen_name() const { return screen_title(screen_); }

void SkyRadar::set_screen(int s) {
  if (s < 0 || s >= SCREEN_COUNT) return;
  screen_ = static_cast<uint8_t>(s);
  redraw_requested_ = true;
  if (s == SCREEN_LIST) list_scroll_ = 0;
  if (s == SCREEN_ALERTS) alert_scroll_ = 0;
}

void SkyRadar::set_screen_by_name(const std::string &name) {
  for (int i = 0; i < SCREEN_COUNT; i++)
    if (name == screen_title(i)) set_screen(i);
}

void SkyRadar::next_screen() { set_screen((screen_ + 1) % SCREEN_COUNT); }
void SkyRadar::prev_screen() { set_screen((screen_ + SCREEN_COUNT - 1) % SCREEN_COUNT); }

void SkyRadar::select_next() {
  std::lock_guard<std::mutex> lock(mutex_);
  const auto &vis = traffic_.visible();
  if (vis.empty()) return;
  size_t i = 0;
  for (; i < vis.size(); i++)
    if (strcmp(vis[i].id, selected_id_) == 0) break;
  copy_str(selected_id_, vis[(i + 1) % vis.size()].id);
}

void SkyRadar::select_prev() {
  std::lock_guard<std::mutex> lock(mutex_);
  const auto &vis = traffic_.visible();
  if (vis.empty()) return;
  size_t i = 0;
  for (; i < vis.size(); i++)
    if (strcmp(vis[i].id, selected_id_) == 0) break;
  if (i >= vis.size()) i = 0;
  copy_str(selected_id_, vis[(i + vis.size() - 1) % vis.size()].id);
}

void SkyRadar::cycle_range() {
  float next = RANGE_STEPS[0];
  for (float s : RANGE_STEPS)
    if (s > range_km_ + 0.5f) {
      next = s;
      break;
    }
  set_range_km(next);
  char t[24];
  snprintf(t, sizeof(t), "Zasięg %.0f km", range_km_);
  show_toast(t);
}

void SkyRadar::ack_alerts() { alerts_.ack_all(); }

void SkyRadar::refresh() { refresh_requested_ = true; }

void SkyRadar::cycle_brightness() {
  brightness_idx_ = (brightness_idx_ + 1) % 4;
#ifdef USE_LIGHT
  if (backlight_ != nullptr) {
    auto call = backlight_->turn_on();
    call.set_brightness(BRIGHTNESS_STEPS[brightness_idx_]);
    call.perform();
  }
#endif
  char t[24];
  snprintf(t, sizeof(t), "Jasność %d%%", static_cast<int>(BRIGHTNESS_STEPS[brightness_idx_] * 100));
  show_toast(t);
}

// Status messages go to the log only: pop-ups over the radar were distracting.
void SkyRadar::show_toast(const std::string &text) {
  ESP_LOGI(TAG, "%s", text.c_str());
  redraw_requested_ = true;
}

void SkyRadar::set_manual_alert(const std::string &key, const std::string &title, const std::string &text,
                                const std::string &severity, int minutes) {
  Severity s = severity == "critical" ? Severity::CRITICAL : severity == "warning" ? Severity::WARNING : Severity::INFO;
  const int64_t now = epoch_now_();
  alerts_.set_manual(key.empty() ? "manual" : key, s, title, text, now,
                     minutes > 0 && now > 0 ? now + static_cast<int64_t>(minutes) * 60 : 0);
  for (const Alert &a : alerts_.take_new())
    alert_callbacks_.call(std::string(severity_name(a.severity)), a.title, a.text, a.key);
}

void SkyRadar::clear_manual_alert(const std::string &key) { alerts_.clear_manual(key); }

// ------------------------------------------------------------------ Home Assistant getters

static std::string fmt_alt_str(int32_t ft) {
  char b[16];
  if (ft == ALT_UNKNOWN) return "?";
  if (ft >= 6500)
    snprintf(b, sizeof(b), "FL%03d", static_cast<int>((ft + 50) / 100));
  else
    snprintf(b, sizeof(b), "%d ft", static_cast<int>(ft));
  return b;
}

static std::string describe(const Aircraft &a, const RouteCache &routes) {
  char b[128];
  std::string route;
  if (a.callsign[0]) {
    const RouteInfo *r = routes.find(a.callsign);
    if (r != nullptr && r->known) route = std::string(" ") + r->from_iata + "→" + r->to_iata;
  }
  snprintf(b, sizeof(b), "%s%s (%s) %s, %.1f km %s%s%s", a.label(), route.c_str(), a.type[0] ? a.type : kind_name(a.kind),
           a.on_ground ? "na ziemi" : fmt_alt_str(a.alt_ft).c_str(), a.dist_km, compass8(a.bearing),
           a.phase != Phase::NONE ? ", " : "", phase_name(a.phase));
  return b;
}

int SkyRadar::count_total() {
  std::lock_guard<std::mutex> lock(mutex_);
  return traffic_.count_visible();
}

int SkyRadar::count_kind(Kind k) {
  std::lock_guard<std::mutex> lock(mutex_);
  return traffic_.count(k);
}

std::string SkyRadar::nearest_text() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (traffic_.visible().empty()) return "brak";
  return describe(traffic_.visible().front(), routes_);
}

float SkyRadar::nearest_distance_km() {
  std::lock_guard<std::mutex> lock(mutex_);
  return traffic_.visible().empty() ? NAN : traffic_.visible().front().dist_km;
}

float SkyRadar::nearest_altitude_ft() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (traffic_.visible().empty()) return NAN;
  const Aircraft &a = traffic_.visible().front();
  if (a.on_ground) return 0;
  return a.alt_ft == ALT_UNKNOWN ? NAN : static_cast<float>(a.alt_ft);
}

std::string SkyRadar::selected_text() {
  std::lock_guard<std::mutex> lock(mutex_);
  const Aircraft *a = selected_locked_();
  return a ? describe(*a, routes_) : "brak";
}

std::string SkyRadar::airport_status_text() {
  const AirportState &st = airport_state_;
  if (st.closed) return "ZAMKNIĘTE do " + fmt_time_(st.until, true);
  if (st.next_start > 0) return "Otwarte, zamknięcie " + fmt_time_(st.next_start, true) + "–" + fmt_time_(st.next_end);
  std::lock_guard<std::mutex> lock(mutex_);
  if (!notam_enabled_) return "Otwarte (brak źródła NOTAM)";
  return feeds_.notam_failures > 0 ? "Otwarte (NOTAM nieaktualne)" : "Otwarte";
}

bool SkyRadar::airport_closed() { return airport_state_.closed; }

std::string SkyRadar::runway_in_use() {
  // Most recent movement within 30 minutes wins, else the wind.
  const int64_t now = epoch_now_();
  for (const Movement &m : movement_log_)
    if (m.runway[0] && m.type != MovementType::GO_AROUND && now > 0 && now - m.time < 1800) return m.runway;
  std::lock_guard<std::mutex> lock(mutex_);
  int rw = runway_for_wind(airport_, metar_);
  return rw >= 0 ? airport_.runway_ends[rw].name : "?";
}

std::string SkyRadar::last_movement_text() {
  if (movement_log_.empty()) return "brak";
  const Movement &m = movement_log_.front();
  char b[96];
  snprintf(b, sizeof(b), "%s %s %s RWY %s%s%s", fmt_time_(m.time).c_str(), m.callsign, movement_name(m.type),
           m.runway[0] ? m.runway : "?", m.other_end[0] ? (m.type == MovementType::TAKEOFF ? " → " : " ← ") : "",
           m.other_end);
  return b;
}

std::string SkyRadar::metar_text() {
  std::lock_guard<std::mutex> lock(mutex_);
  return metar_.valid ? metar_.raw : "brak";
}

std::string SkyRadar::frequencies_text() const {
  std::string s;
  for (const auto &f : frequencies_) s += (s.empty() ? "" : ", ") + f.first + " " + f.second;
  return s.empty() ? "brak" : s;
}

std::string SkyRadar::wind_text() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!metar_.valid) return "?";
  char b[32];
  if (metar_.wdir < 0)
    snprintf(b, sizeof(b), "zmienny %d kt", metar_.wspd);
  else
    snprintf(b, sizeof(b), "%03d° %d kt%s", metar_.wdir, metar_.wspd, metar_.wgst ? " w porywach" : "");
  return b;
}

int SkyRadar::notam_count() {
  std::lock_guard<std::mutex> lock(mutex_);
  return static_cast<int>(notams_.size());
}

std::string SkyRadar::alert_text() const {
  const Alert *a = alerts_.top();
  if (a == nullptr) return "brak";
  std::string s = a->title;
  if (!a->text.empty()) s += ": " + a->text;
  if (s.size() > 250) s.resize(250);
  return s;
}

bool SkyRadar::emergency_nearby() {
  std::lock_guard<std::mutex> lock(mutex_);
  for (const Aircraft &a : traffic_.visible())
    if (a.emergency != Emergency::NONE) return true;
  return false;
}

bool SkyRadar::military_nearby() {
  std::lock_guard<std::mutex> lock(mutex_);
  for (const Aircraft &a : traffic_.visible())
    if (a.military) return true;
  return false;
}

std::string SkyRadar::fmt_time_(int64_t epoch, bool with_day) const {
  if (epoch <= 0) return "?";
  if (epoch > 4000000000LL) return "odwołania";
  ESPTime t = ESPTime::from_epoch_local(static_cast<time_t>(epoch));
  if (with_day && time_ != nullptr) {
    ESPTime now = time_->now();
    if (now.is_valid() && (now.day_of_year != t.day_of_year || now.year != t.year)) return t.strftime("%d.%m %H:%M");
  }
  return t.strftime("%H:%M");
}

}  // namespace sky_radar
}  // namespace esphome
