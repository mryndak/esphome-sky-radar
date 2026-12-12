#include "traffic.h"
#include "geo.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace esphome {
namespace sky_radar {

static const uint32_t TRAIL_INTERVAL_MS = 15000;
static const uint32_t ALT_INTERVAL_MS = 30000;
static const uint32_t ADSB_PREFERRED_MS = 20000;  // an ADS-B position this fresh beats OGN

static bool movement_kind(Kind k) {
  return k == Kind::AIRLINE || k == Kind::GA || k == Kind::HELI || k == Kind::MILITARY || k == Kind::UNKNOWN;
}

static int32_t agl_of(const Aircraft &a, const Airport &ap) {
  if (a.on_ground) return 0;
  if (a.alt_ft == ALT_UNKNOWN) return INT32_MAX;
  return a.alt_ft - ap.elevation_ft;
}

Phase detect_phase(Aircraft &a, const Airport &ap) {
  a.runway = -1;
  if (ap.runway_ends.size() < 2 || !movement_kind(a.kind)) return Phase::NONE;
  const int32_t agl = agl_of(a, ap);
  const double d_arp = distance_km(a.lat, a.lon, ap.lat, ap.lon);
  const bool has_track = a.track >= 0;

  if ((a.on_ground || (agl < 200 && a.gs_kt >= 0 && a.gs_kt < 50)) && d_arp < 5) return Phase::GROUND;

  // Final: on the extended centre line before a threshold, heading the landing direction, low.
  if (has_track && agl < 4500 && (!a.has_vs || a.vs_fpm < 300)) {
    for (size_t i = 0; i < ap.runway_ends.size(); i++) {
      const RunwayEnd &e = ap.runway_ends[i];
      const double dt = distance_km(a.lat, a.lon, e.lat, e.lon);
      if (dt > 18) continue;
      const double to_thr = bearing_deg(a.lat, a.lon, e.lat, e.lon);
      const bool on_axis = std::fabs(angle_diff(to_thr, e.heading)) < 12 || (dt < 1.5 && agl < 600);
      if (on_axis && std::fabs(angle_diff(a.track, e.heading)) < 30) {
        a.runway = static_cast<int8_t>(i);
        return Phase::FINAL;
      }
    }
  }
  if (has_track && a.has_vs) {
    const double to_arp = bearing_deg(a.lat, a.lon, ap.lat, ap.lon);
    if (d_arp < 35 && agl < 10000 && a.vs_fpm < -250 && std::fabs(angle_diff(a.track, to_arp)) < 70)
      return Phase::APPROACH;
    const double from_arp = norm360(to_arp + 180);
    if (d_arp < 30 && agl < 12000 && a.vs_fpm > 300 && (std::fabs(angle_diff(a.track, from_arp)) < 80 || d_arp < 3)) {
      if (d_arp < 10) {
        // Take-off from end i flies that end's landing heading.
        double best = 31;
        for (size_t i = 0; i < ap.runway_ends.size(); i++) {
          double diff = std::fabs(angle_diff(a.track, ap.runway_ends[i].heading));
          if (diff < best) {
            best = diff;
            a.runway = static_cast<int8_t>(i);
          }
        }
      }
      return Phase::DEPARTURE;
    }
  }
  return Phase::NONE;
}

void Traffic::apply_live_fields_(Aircraft &dst, const Aircraft &src) {
  if (src.callsign[0]) copy_str(dst.callsign, src.callsign);
  if (src.reg[0]) copy_str(dst.reg, src.reg);
  if (src.type[0]) copy_str(dst.type, src.type);
  // Keep a more specific kind from ADS-B when OGN only says "powered aircraft".
  if (src.source == Source::ADSB || dst.source == Source::OGN || dst.kind == Kind::UNKNOWN) dst.kind = src.kind;
  dst.source = src.source;
  dst.ogn_type = src.ogn_type;
  dst.lat = src.lat;
  dst.lon = src.lon;
  dst.alt_ft = src.alt_ft;
  dst.on_ground = src.on_ground;
  dst.vs_fpm = src.vs_fpm;
  dst.has_vs = src.has_vs;
  if (src.gs_kt >= 0) dst.gs_kt = src.gs_kt;
  if (src.track >= 0) dst.track = src.track;
  dst.squawk = src.squawk;
  dst.has_squawk = src.has_squawk;
  dst.emergency = src.emergency;
  dst.military = src.military || dst.military;
  dst.military_alert_type = src.military_alert_type || dst.military_alert_type;
  dst.seen_ms = src.seen_ms;
}

void Traffic::merge_adsb(const std::vector<Aircraft> &snapshot) {
  for (const Aircraft &s : snapshot) {
    bool found = false;
    for (Aircraft &a : all_) {
      if (strcmp(a.id, s.id) == 0) {
        if (s.seen_ms >= a.seen_ms || a.source == Source::OGN) apply_live_fields_(a, s);
        found = true;
        break;
      }
    }
    if (!found) all_.push_back(s);
  }
}

void Traffic::update_ogn(const Aircraft &s) {
  for (Aircraft &a : all_) {
    if (strcmp(a.id, s.id) == 0) {
      if (a.source == Source::ADSB && s.seen_ms - a.seen_ms < ADSB_PREFERRED_MS) return;
      apply_live_fields_(a, s);
      return;
    }
  }
  all_.push_back(s);
}

void Traffic::record_history_(Aircraft &a, uint32_t now_ms) {
  if (a.trail_n == 0 || now_ms - a.trail_ms >= TRAIL_INTERVAL_MS) {
    for (int i = TRAIL_LEN - 1; i > 0; i--) {
      a.trail_lat[i] = a.trail_lat[i - 1];
      a.trail_lon[i] = a.trail_lon[i - 1];
    }
    a.trail_lat[0] = static_cast<float>(a.lat);
    a.trail_lon[0] = static_cast<float>(a.lon);
    if (a.trail_n < TRAIL_LEN) a.trail_n++;
    a.trail_ms = now_ms;
  }
  if (a.alt_ft != ALT_UNKNOWN && (a.alt_n == 0 || now_ms - a.alt_ms >= ALT_INTERVAL_MS)) {
    if (a.alt_n == ALT_HIST_LEN) {
      memmove(a.alt_hist, a.alt_hist + 1, sizeof(a.alt_hist[0]) * (ALT_HIST_LEN - 1));
      a.alt_n--;
    }
    a.alt_hist[a.alt_n++] = static_cast<int16_t>(std::max<int32_t>(-1000, std::min<int32_t>(a.alt_ft / 10, 32000)));
    a.alt_ms = now_ms;
  }
}

Movement Traffic::make_movement_(const Aircraft &a, MovementType t, int runway, int64_t now_epoch,
                                 const RouteCache *routes) const {
  Movement m;
  m.time = now_epoch;
  m.type = t;
  copy_str(m.callsign, a.label());
  copy_str(m.type_code, a.type);
  m.kind = a.kind;
  if (airport_ != nullptr && runway >= 0 && static_cast<size_t>(runway) < airport_->runway_ends.size())
    copy_str(m.runway, airport_->runway_ends[runway].name.c_str());
  if (routes != nullptr && a.callsign[0]) {
    const RouteInfo *r = routes->find(a.callsign);
    if (r != nullptr && r->known) copy_str(m.other_end, t == MovementType::TAKEOFF ? r->to_iata : r->from_iata);
  }
  return m;
}

void Traffic::detect_movement_(Aircraft &a, uint32_t now_ms, int64_t now_epoch, std::vector<Movement> &events,
                               const RouteCache *routes) {
  if (airport_ == nullptr) return;
  const int32_t agl = agl_of(a, *airport_);
  const double d_arp = distance_km(a.lat, a.lon, airport_->lat, airport_->lon);

  if (a.phase == Phase::FINAL) {
    if (a.final_ms == 0) a.takeoff_reported = false;  // a new approach: a go-around may follow
    a.final_ms = now_ms;
    a.final_runway = a.runway;
    a.final_agl = agl;
    const RunwayEnd &e = airport_->runway_ends[a.runway];
    a.final_thr_km = static_cast<float>(distance_km(a.lat, a.lon, e.lat, e.lon));
  }
  const bool recent_final = a.final_ms != 0 && now_ms - a.final_ms < 300000;

  if (a.phase == Phase::GROUND) {
    if (!a.landing_reported && recent_final) {
      events.push_back(make_movement_(a, MovementType::LANDING, a.final_runway, now_epoch, routes));
      a.landing_reported = true;
    }
    a.final_ms = 0;
    a.takeoff_reported = false;
    a.seen_on_ground = true;
    return;
  }

  if (a.phase == Phase::DEPARTURE && agl < 3000 && d_arp < 10 && !a.takeoff_reported) {
    // Climbing away low right after a final, without a touchdown, is a go-around.
    const bool go_around = recent_final && !a.landing_reported;
    events.push_back(make_movement_(a, go_around ? MovementType::GO_AROUND : MovementType::TAKEOFF,
                                    go_around ? a.final_runway : a.runway, now_epoch, routes));
    a.takeoff_reported = true;  // until the next final or touchdown
    a.final_ms = 0;
    a.landing_reported = false;
    a.seen_on_ground = false;
  }
}

void Traffic::landed_out_of_coverage_(const Aircraft &a, uint32_t now_ms, int64_t now_epoch,
                                      std::vector<Movement> &events, const RouteCache *routes) {
  // Receivers often lose aircraft below ~1000 ft. Short final, then gone: it landed.
  if (airport_ == nullptr || a.landing_reported || a.final_ms == 0) return;
  if (a.seen_ms - a.final_ms > 90000 || a.final_agl > 1500 || a.final_thr_km > 6) return;
  events.push_back(make_movement_(a, MovementType::LANDING, a.final_runway, now_epoch, routes));
}

void Traffic::tick(uint32_t now_ms, int64_t now_epoch, std::vector<Movement> &events, const RouteCache *routes) {
  // Expire.
  for (size_t i = 0; i < all_.size();) {
    const Aircraft &a = all_[i];
    uint32_t timeout = a.source == Source::OGN ? ogn_timeout_ms_ : adsb_timeout_ms_;
    if (now_ms - a.seen_ms > timeout) {
      landed_out_of_coverage_(a, now_ms, now_epoch, events, routes);
      all_.erase(all_.begin() + static_cast<long>(i));
    } else {
      i++;
    }
  }
  // Derived values.
  for (Aircraft &a : all_) {
    a.dist_km = static_cast<float>(distance_km(home_lat_, home_lon_, a.lat, a.lon));
    a.bearing = static_cast<float>(bearing_deg(home_lat_, home_lon_, a.lat, a.lon));
    record_history_(a, now_ms);
    if (airport_ != nullptr) {
      a.phase = detect_phase(a, *airport_);
      detect_movement_(a, now_ms, now_epoch, events, routes);
    }
  }
  // Keep the list bounded: drop the farthest beyond the limit.
  std::sort(all_.begin(), all_.end(), [](const Aircraft &x, const Aircraft &y) { return x.dist_km < y.dist_km; });
  const float keep_km = range_km_ * 1.5f + 10;
  while (!all_.empty() && (all_.size() > max_aircraft_ || all_.back().dist_km > keep_km)) all_.pop_back();

  visible_.clear();
  for (const Aircraft &a : all_)
    if (a.dist_km <= range_km_) visible_.push_back(a);
}

const Aircraft *Traffic::find_visible(const char *id) const {
  for (const Aircraft &a : visible_)
    if (strcmp(a.id, id) == 0) return &a;
  return nullptr;
}

int Traffic::count(Kind k) const {
  int n = 0;
  for (const Aircraft &a : visible_)
    if (a.kind == k) n++;
  return n;
}

}  // namespace sky_radar
}  // namespace esphome
