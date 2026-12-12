#include "alerts.h"
#include "geo.h"
#include "notam.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace esphome {
namespace sky_radar {

void AlertManager::begin_cycle() {
  for (Alert &a : items_) a.raised_this_cycle = false;
}

void AlertManager::raise(const std::string &key, Severity sev, const std::string &title, const std::string &text,
                         const std::string &source, int64_t now, int64_t start, int64_t end) {
  for (Alert &a : items_) {
    if (a.key == key) {
      bool escalated = sev > a.severity;
      a.severity = sev;
      a.title = title;
      a.text = text;
      a.start = start;
      a.end = end;
      a.raised_this_cycle = true;
      if (escalated) {
        a.acked = false;
        new_.push_back(a);
      }
      return;
    }
  }
  Alert a;
  a.key = key;
  a.severity = sev;
  a.title = title;
  a.text = text;
  a.source = source;
  a.created = now;
  a.start = start;
  a.end = end;
  a.raised_this_cycle = true;
  items_.push_back(a);
  new_.push_back(a);
}

void AlertManager::end_cycle(int64_t now) {
  std::vector<std::string> expired;
  for (const auto &me : manual_expiry_)
    if (me.second > 0 && now >= me.second) expired.push_back(me.first);
  for (const std::string &k : expired) clear_manual(k);
  items_.erase(std::remove_if(items_.begin(), items_.end(),
                              [](const Alert &a) { return !a.manual && !a.raised_this_cycle; }),
               items_.end());
  sort_();
}

void AlertManager::set_manual(const std::string &key, Severity sev, const std::string &title, const std::string &text,
                              int64_t now, int64_t expires) {
  const std::string k = "ha:" + key;
  for (Alert &a : items_) {
    if (a.key == k) {
      a.severity = sev;
      a.title = title;
      a.text = text;
      a.acked = false;
      new_.push_back(a);
      sort_();
      return;
    }
  }
  Alert a;
  a.key = k;
  a.severity = sev;
  a.title = title;
  a.text = text;
  a.source = "ha";
  a.created = now;
  a.manual = true;
  items_.push_back(a);
  new_.push_back(a);
  manual_expiry_.erase(std::remove_if(manual_expiry_.begin(), manual_expiry_.end(),
                                      [&](const std::pair<std::string, int64_t> &p) { return p.first == key; }),
                       manual_expiry_.end());
  if (expires > 0) manual_expiry_.emplace_back(key, expires);
  sort_();
}

void AlertManager::clear_manual(const std::string &key) {
  const std::string k = "ha:" + key;
  items_.erase(std::remove_if(items_.begin(), items_.end(),
                              [&](const Alert &a) { return a.manual && (key.empty() || a.key == k); }),
               items_.end());
  manual_expiry_.erase(
      std::remove_if(manual_expiry_.begin(), manual_expiry_.end(),
                     [&](const std::pair<std::string, int64_t> &p) { return key.empty() || p.first == key; }),
      manual_expiry_.end());
}

void AlertManager::ack_all() {
  for (Alert &a : items_) a.acked = true;
}

int AlertManager::count(Severity min_sev, bool unacked_only) const {
  int n = 0;
  for (const Alert &a : items_)
    if (a.severity >= min_sev && (!unacked_only || !a.acked)) n++;
  return n;
}

const Alert *AlertManager::top_unacked(Severity min_sev) const {
  for (const Alert &a : items_)  // sorted: most severe first
    if (!a.acked && a.severity >= min_sev) return &a;
  return nullptr;
}

std::vector<Alert> AlertManager::take_new() {
  std::vector<Alert> out;
  out.swap(new_);
  return out;
}

void AlertManager::sort_() {
  std::stable_sort(items_.begin(), items_.end(), [](const Alert &x, const Alert &y) {
    if (x.severity != y.severity) return x.severity > y.severity;
    return x.created > y.created;
  });
}

static std::string fmt_alt(int32_t ft) {
  char b[16];
  if (ft == ALT_UNKNOWN) return "?";
  if (ft >= 6500)
    snprintf(b, sizeof(b), "FL%03d", static_cast<int>((ft + 50) / 100));
  else
    snprintf(b, sizeof(b), "%d ft", static_cast<int>(ft));
  return b;
}

void build_alerts(AlertManager &mgr, const std::vector<Aircraft> &visible, const std::vector<Notam> &notams,
                  const Airport &ap, const FeedStatus &feeds, int64_t now, const AlertOptions &opt,
                  const std::vector<Zone> *zones) {
  mgr.begin_cycle();

  // Emergencies.
  for (const Aircraft &a : visible) {
    if (a.emergency == Emergency::NONE) continue;
    const char *what = "stan alarmowy";
    switch (a.emergency) {
      case Emergency::GENERAL:
        what = "sytuacja awaryjna (7700)";
        break;
      case Emergency::RADIO:
        what = "brak łączności (7600)";
        break;
      case Emergency::HIJACK:
        what = "bezprawne przejęcie (7500)";
        break;
      default:
        break;
    }
    char text[96];
    snprintf(text, sizeof(text), "%s, %s, %.0f km %s", a.type[0] ? a.type : kind_name(a.kind), fmt_alt(a.alt_ft).c_str(),
             a.dist_km, compass8(a.bearing));
    mgr.raise(std::string("sq:") + a.id, Severity::CRITICAL, std::string(a.label()) + ": " + what, text, "squawk", now);
  }

  // Military traffic.
  std::string ad_list, mil_list;
  int ad_n = 0, mil_n = 0;
  for (const Aircraft &a : visible) {
    if (!a.military) continue;
    std::string item = a.label();
    if (a.type[0]) item += std::string(" (") + a.type + ")";
    if (a.military_alert_type) {
      if (ad_n++ < 4) ad_list += (ad_list.empty() ? "" : ", ") + item;
    }
    if (mil_n++ < 4) mil_list += (mil_list.empty() ? "" : ", ") + item;
  }
  if (opt.air_defence_warning && ad_n > 0) {
    mgr.raise("mil:ad", Severity::WARNING, "Lotnictwo wojskowe: myśliwce/tankowce/AWACS", ad_list, "military", now);
  }
  if (opt.military_info && mil_n > 0) {
    char title[48];
    snprintf(title, sizeof(title), "Ruch wojskowy: %d w zasięgu", mil_n);
    mgr.raise("mil", Severity::INFO, title, mil_list, "military", now);
  }

  // NOTAMs: active ones at WARNING+, and critical ones starting soon.
  for (const Notam &n : notams) {
    const bool active = notam_active(n, now);
    const bool soon = !active && n.start > now && n.start - now <= opt.upcoming_window_s;
    std::string title = n.title;
    if (strcmp(n.location, ap.icao.c_str()) != 0 && n.location[0]) title += std::string(" (") + n.location + ")";
    if (active && n.severity >= Severity::WARNING) {
      mgr.raise(std::string("notam:") + n.id, n.severity, title, n.text, "notam", now, n.start, n.end);
    } else if (soon && n.severity == Severity::CRITICAL) {
      mgr.raise(std::string("notam:") + n.id, Severity::WARNING, "Zaplanowane: " + title, n.text, "notam", now,
                n.start, n.end);
    }
  }

  // Airspace reservations (PAŻP use plan): zones over home, active restricted / danger zones nearby,
  // and zones over home that start within 24 h.
  if (zones != nullptr) {
    for (const Zone &z : *zones) {
      const bool active = zone_active(z, now);
      const bool hard = strcmp(z.type, "R") == 0 || strcmp(z.type, "ADHOC") == 0 || strcmp(z.type, "D") == 0;
      char text[112];
      if (z.inside)
        snprintf(text, sizeof(text), "%s-%s%s%s%s%s", z.lower, z.upper, z.unit[0] ? " · " : "", z.unit,
                 z.remarks[0] ? " · " : "", z.remarks);
      else
        snprintf(text, sizeof(text), "%s-%s · %.0f km%s%s", z.lower, z.upper, z.dist_km, z.remarks[0] ? " · " : "",
                 z.remarks);
      char title[64];
      const std::string key = std::string("zone:") + z.designator;
      if (active && (z.inside || hard)) {
        if (z.inside)
          snprintf(title, sizeof(title), "Strefa nad Tobą: %s (%s)", z.designator, z.type);
        else
          snprintf(title, sizeof(title), "Strefa %s aktywna (%s)", z.designator, z.type);
        mgr.raise(key, zone_severity(z, now), title, text, "PAŻP", now, z.start, z.end);
      } else if (!active && z.inside && z.start > now) {
        snprintf(title, sizeof(title), "Zaplanowana strefa nad Tobą: %s", z.designator);
        mgr.raise(key, Severity::INFO, title, text, "PAŻP", now, z.start, z.end);
      }
    }
  }

  // Data feeds.
  if (feeds.adsb_enabled && feeds.adsb_failures >= 3) {
    char text[64];
    snprintf(text, sizeof(text), "%d nieudanych zapytań, ostatni status %d", feeds.adsb_failures,
             feeds.adsb_last_status);
    mgr.raise("feed:adsb", Severity::WARNING, "Brak danych ADS-B", text, "feed", now);
  }
  if (feeds.notam_enabled && feeds.notam_failures >= 2) {
    char text[64];
    snprintf(text, sizeof(text), "ostatni status %d", feeds.notam_last_status);
    mgr.raise("feed:notam", Severity::INFO, "NOTAM-y niedostępne", text, "feed", now);
  }
  if (feeds.ogn_enabled && !feeds.ogn_connected && feeds.ogn_down_ms > 300000) {
    mgr.raise("feed:ogn", Severity::INFO, "Brak połączenia z OGN", "szybowce i paralotnie niewidoczne", "feed", now);
  }

  mgr.end_cycle(now);
}

AirportState airport_state(const std::vector<Notam> &notams, const Airport &ap, int64_t now, int64_t window_s) {
  AirportState st;
  for (const Notam &n : notams) {
    if (strcmp(n.location, ap.icao.c_str()) != 0) continue;
    const bool closure = n.category == NotamCategory::AERODROME_CLOSED ||
                         (n.category == NotamCategory::RUNWAY_CLOSED && n.severity == Severity::CRITICAL);
    if (!closure) continue;
    if (notam_active(n, now)) {
      if (!st.closed || n.end > st.until) {
        st.closed = true;
        st.reason = n.title;
        st.until = n.end;
      }
    } else if (n.start > now && n.start - now <= window_s) {
      if (st.next_start == 0 || n.start < st.next_start) {
        st.next_start = n.start;
        st.next_end = n.end;
      }
    }
  }
  return st;
}

}  // namespace sky_radar
}  // namespace esphome
