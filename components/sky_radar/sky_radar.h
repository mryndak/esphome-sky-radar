#pragma once

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include "esphome/core/automation.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/core/preferences.h"
#include "esphome/components/display/display.h"
#include "esphome/components/time/real_time_clock.h"
#ifdef USE_TOUCHSCREEN
#include "esphome/components/touchscreen/touchscreen.h"
#endif
#ifdef USE_LIGHT
#include "esphome/components/light/light_state.h"
#endif

#include "airport_info.h"
#include "airspace.h"
#include "alerts.h"
#include "gesture.h"
#include "routes.h"
#include "traffic.h"
#include "types.h"

namespace esphome {
namespace sky_radar {

enum Screen : uint8_t { SCREEN_RADAR = 0, SCREEN_LIST, SCREEN_DETAILS, SCREEN_AIRPORT, SCREEN_ALERTS, SCREEN_COUNT };

class SkyRadar : public Component
#ifdef USE_TOUCHSCREEN
    ,
                 public touchscreen::TouchListener
#endif
{
 public:
  // ---- configuration (from __init__.py)
  void set_home(double lat, double lon) {
    home_lat_ = lat;
    home_lon_ = lon;
  }
  void set_range_km(float km);
  void set_time(time::RealTimeClock *t) { time_ = t; }
  void set_fonts(display::BaseFont *s, display::BaseFont *m, display::BaseFont *l, display::BaseFont *xl) {
    f_small_ = s;
    f_medium_ = m;
    f_large_ = l;
    f_xlarge_ = xl;
  }
  void set_adsb(bool enabled, const std::string &url, uint32_t interval_ms) {
    adsb_enabled_ = enabled;
    adsb_url_ = url;
    adsb_interval_ms_ = interval_ms;
  }
  void set_ogn(bool enabled, const std::string &host, uint16_t port) {
    ogn_enabled_ = enabled;
    ogn_host_ = host;
    ogn_port_ = port;
  }
  void set_metar(bool enabled, const std::string &url, uint32_t interval_ms) {
    metar_enabled_ = enabled;
    metar_url_ = url;
    metar_interval_ms_ = interval_ms;
  }
  void set_notam(bool enabled, const std::string &url, const std::string &api_key, const std::string &locations,
                 uint32_t interval_ms) {
    notam_enabled_ = enabled;
    notam_url_ = url;
    notam_api_key_ = api_key;
    notam_locations_ = locations;
    notam_interval_ms_ = interval_ms;
  }
  void set_routes(bool enabled, const std::string &url) {
    routes_enabled_ = enabled;
    routes_url_ = url;
  }
  void set_airport(const std::string &icao, const std::string &iata, const std::string &name, int elevation_ft) {
    airport_.icao = icao;
    airport_.iata = iata;
    airport_.name = name;
    airport_.elevation_ft = elevation_ft;
  }
  void add_runway(const std::string &name_a, double lat_a, double lon_a, const std::string &name_b, double lat_b,
                  double lon_b);
  void add_frequency(const std::string &name, const std::string &mhz) { frequencies_.emplace_back(name, mhz); }
  void set_magnetic_declination(float deg) { magdec_ = deg; }
  void set_alert_options(bool military_info, bool air_defence_warning) {
    alert_opt_.military_info = military_info;
    alert_opt_.air_defence_warning = air_defence_warning;
  }
#ifdef USE_TOUCHSCREEN
  void set_touchscreen(touchscreen::Touchscreen *ts) { touchscreen_ = ts; }
#endif
#ifdef USE_LIGHT
  void set_backlight(light::LightState *l) { backlight_ = l; }
#endif

  // ---- component
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }

  // ---- display
  void draw(display::Display &it);

#ifdef USE_TOUCHSCREEN
  // ---- touch (touchscreen::TouchListener)
  void touch(touchscreen::TouchPoint tp) override;
  void update(const touchscreen::TouchPoints_t &tpoints) override;
  void release() override;
#endif
  /// Gesture entry points, also usable from YAML lambdas.
  void touch_down(int x, int y);
  void touch_move(int x, int y);
  void touch_up();

  // ---- actions (Home Assistant, lambdas)
  void next_screen();
  void prev_screen();
  void set_screen(int s);
  void set_screen_by_name(const std::string &name);
  int get_screen() const { return screen_; }
  std::string get_screen_name() const;
  static const char *screen_title(int s);
  void select_next();
  void select_prev();
  void cycle_range();
  float get_range_km() const { return range_km_; }
  void set_auto_cycle(bool on) { auto_cycle_ = on; }
  bool get_auto_cycle() const { return auto_cycle_; }
  void ack_alerts();
  void refresh();
  void cycle_brightness();
  void show_toast(const std::string &text);
  /// severity: "info", "warning", "critical". minutes: 0 = until cleared.
  void set_manual_alert(const std::string &key, const std::string &title, const std::string &text,
                        const std::string &severity, int minutes);
  void clear_manual_alert(const std::string &key);
  /// Move the radar centre (persisted). Use e.g. the Home Assistant home zone.
  void set_location(double lat, double lon);
  /// Watch another airport by ICAO code (persisted). Data is looked up on the internet.
  void set_airport_icao(const std::string &icao);
  /// Forget the settings changed at run time and use the YAML configuration again.
  void reset_settings();
  /// NOTAM API key set from Home Assistant (persisted, overrides YAML). Empty: back to the YAML key.
  void set_notam_api_key(const std::string &key);
  /// The component drives display refreshes: fast on the radar screen (sweep animation), 1 s elsewhere,
  /// immediately after a touch. Give the display `update_interval: never`.
  void set_display(display::Display *d) { display_ = d; }
  void set_airspace(bool enabled, const std::string &url, uint32_t interval_ms) {
    airspace_enabled_ = enabled;
    airspace_url_ = url;
    airspace_interval_ms_ = interval_ms;
  }
  int zone_count(bool active_only);
  std::string zones_text();
  void set_sweep(bool on, uint32_t period_ms, uint32_t frame_ms) {
    sweep_ = on;
    sweep_period_ms_ = period_ms;
    sweep_frame_ms_ = frame_ms;
  }
  void set_sweep_enabled(bool on) { sweep_ = on; }
  bool get_sweep_enabled() const { return sweep_; }
  /// "" when no key, otherwise a mask: the key itself is never sent back.
  std::string notam_api_key_masked();
  double get_latitude() const { return home_lat_; }
  double get_longitude() const { return home_lon_; }
  std::string get_airport_icao();
  std::string get_airport_name();

  // ---- state for Home Assistant (template sensors)
  int count_total();
  int count_kind(Kind k);
  std::string nearest_text();
  float nearest_distance_km();
  float nearest_altitude_ft();
  std::string selected_text();
  std::string airport_status_text();
  bool airport_closed();
  std::string runway_in_use();
  std::string last_movement_text();
  int movements_today(bool landings) const { return landings ? landings_today_ : takeoffs_today_; }
  std::string metar_text();
  std::string frequencies_text() const;
  std::string wind_text();
  int notam_count();
  int alert_count(int min_severity) const { return alerts_.count(static_cast<Severity>(min_severity), false); }
  std::string alert_text() const;
  bool has_unacked_critical() const { return alerts_.top_unacked(Severity::CRITICAL) != nullptr; }
  bool emergency_nearby();
  bool military_nearby();
  bool adsb_ok() const { return adsb_ok_; }
  bool ogn_connected() const { return ogn_connected_; }

  // ---- automations
  void add_on_alert_callback(std::function<void(std::string, std::string, std::string, std::string)> &&cb) {
    alert_callbacks_.add(std::move(cb));
  }
  void add_on_movement_callback(std::function<void(std::string, std::string, std::string, std::string)> &&cb) {
    movement_callbacks_.add(std::move(cb));
  }

 protected:
  // network (own FreeRTOS tasks)
  static void net_task_trampoline_(void *arg);
  static void ogn_task_trampoline_(void *arg);
  void net_task_();
  void ogn_task_();
  void fetch_adsb_();
  void fetch_metar_();
  void fetch_notams_();
  void fetch_one_route_();
  void fetch_airport_(const std::string &icao);
  void save_settings_();
  void apply_location_locked_(double lat, double lon);
  std::string expand_url_(const std::string &tpl, const char *callsign = "") const;
  int64_t epoch_now_() const;

  // main loop processing
  void process_();
  void handle_gesture_(const Gesture &g);
  void ensure_selection_();
  const Aircraft *selected_locked_() const;  // caller holds mutex_

  // drawing helpers (ui.cpp), called with mutex_ held
  void draw_status_bar_(display::Display &it);
  void draw_banner_(display::Display &it);
  void draw_radar_(display::Display &it);
  void draw_radar_panel_(display::Display &it, const Aircraft *a);
  void draw_list_(display::Display &it);
  void draw_details_(display::Display &it);
  void draw_airport_(display::Display &it);
  void draw_alerts_(display::Display &it);
  void draw_footer_(display::Display &it, const char *hint);
  void label_box_(display::Display &it, int x, int y, display::BaseFont *f, Color c, display::TextAlign align,
                  const char *s);
  void draw_aircraft_icon_(display::Display &it, const Aircraft &a, int x, int y, Color c);
  std::string fmt_time_(int64_t epoch, bool with_day = false) const;
  bool banner_visible_() const;

  // configuration
  double home_lat_{0}, home_lon_{0};
  float range_km_{25};
  time::RealTimeClock *time_{nullptr};
  display::BaseFont *f_small_{nullptr}, *f_medium_{nullptr}, *f_large_{nullptr}, *f_xlarge_{nullptr};
  bool adsb_enabled_{true};
  std::string adsb_url_;
  uint32_t adsb_interval_ms_{10000};
  bool ogn_enabled_{true};
  std::string ogn_host_{"aprs.glidernet.org"};
  uint16_t ogn_port_{14580};
  bool metar_enabled_{true};
  std::string metar_url_;
  uint32_t metar_interval_ms_{600000};
  std::atomic<bool> notam_enabled_{false};
  bool yaml_notam_enabled_{false};
  std::string yaml_notam_key_;
  ESPPreferenceObject key_pref_;
  ESPPreferenceObject notam_ts_pref_;
  int64_t last_notam_epoch_{0};
  std::atomic<bool> notam_force_{false};
  std::string notam_url_, notam_api_key_, notam_locations_;
  uint32_t notam_interval_ms_{3 * 3600 * 1000};
  bool routes_enabled_{true};
  std::string routes_url_;
  Airport airport_;
  FrequencyList frequencies_;
  Airport yaml_airport_;  // as configured, restored when that ICAO is selected again
  FrequencyList yaml_frequencies_;
  double yaml_lat_{0}, yaml_lon_{0};
  float yaml_range_{25};
  float magdec_{6.0f};
  ESPPreferenceObject pref_;
  bool prefs_ready_{false};
  std::string pending_airport_;  // ICAO waiting for the network task (guarded by mutex_)
  std::atomic<bool> airport_changed_{false};
  std::string airport_lookup_error_;
  AlertOptions alert_opt_;
#ifdef USE_TOUCHSCREEN
  touchscreen::Touchscreen *touchscreen_{nullptr};
#endif
#ifdef USE_LIGHT
  light::LightState *backlight_{nullptr};
#endif

  // shared with the network tasks (guarded by mutex_)
  mutable std::mutex mutex_;
  Traffic traffic_;
  RouteCache routes_{24};
  Metar metar_;
  std::vector<Notam> notams_;
  FeedStatus feeds_;
  display::Display *display_{nullptr};
  bool airspace_enabled_{true};
  std::string airspace_url_;
  uint32_t airspace_interval_ms_{600000};
  std::vector<Zone> zones_;  // guarded by mutex_
  void fetch_airspace_();
  void draw_zones_(display::Display &it);
  bool sweep_{true};
  uint32_t sweep_period_ms_{4000};
  uint32_t sweep_frame_ms_{125};
  uint32_t last_frame_ms_{0};
  std::atomic<bool> redraw_requested_{false};
  bool bogus_warned_{false};
  uint64_t frame_us_sum_{0};
  uint32_t frame_count_{0};
  void draw_sweep_(display::Display &it, float angle);
  std::atomic<bool> refresh_requested_{false};
  std::atomic<bool> ogn_reconnect_{false};
  std::atomic<bool> adsb_ok_{false};
  std::atomic<bool> ogn_connected_{false};
  uint32_t last_adsb_ok_ms_{0};
  uint32_t notam_fetched_ms_{0};
  uint32_t metar_fetched_ms_{0};

  // main loop only
  AlertManager alerts_;
  AirportState airport_state_;
  std::vector<Movement> movement_log_;  // newest first, max 6
  int landings_today_{0}, takeoffs_today_{0};
  int today_yday_{-1};
  uint32_t last_process_ms_{0};
  uint32_t last_cycle_ms_{0};
  uint8_t screen_{SCREEN_RADAR};
  bool auto_cycle_{false};
  char selected_id_[12]{};
  int list_scroll_{0};
  int alert_scroll_{0};
  uint8_t brightness_idx_{0};
  GestureRecognizer gestures_;
  bool touch_active_{false};

  CallbackManager<void(std::string, std::string, std::string, std::string)> alert_callbacks_;
  CallbackManager<void(std::string, std::string, std::string, std::string)> movement_callbacks_;
};

/// on_alert: severity, title, text, key
class AlertTrigger : public Trigger<std::string, std::string, std::string, std::string> {
 public:
  explicit AlertTrigger(SkyRadar *parent) {
    parent->add_on_alert_callback([this](std::string sev, std::string title, std::string text, std::string key) {
      this->trigger(sev, title, text, key);
    });
  }
};

/// on_movement: type ("landing"/"takeoff"/"go_around"), callsign, runway, other airport (IATA)
class MovementTrigger : public Trigger<std::string, std::string, std::string, std::string> {
 public:
  explicit MovementTrigger(SkyRadar *parent) {
    parent->add_on_movement_callback([this](std::string type, std::string cs, std::string rwy, std::string other) {
      this->trigger(type, cs, rwy, other);
    });
  }
};

}  // namespace sky_radar
}  // namespace esphome
