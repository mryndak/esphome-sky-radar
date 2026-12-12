#pragma once
// Alerts: built every cycle from the traffic, the NOTAMs and the health of the data feeds,
// plus manual alerts pushed from Home Assistant.

#include <string>
#include <vector>

#include "types.h"
#include "airspace.h"

namespace esphome {
namespace sky_radar {

struct Alert {
  std::string key;
  Severity severity{Severity::INFO};
  std::string title;
  std::string text;
  std::string source;  // "notam", "squawk", "military", "feed", "ha"
  int64_t created{0};
  int64_t start{0}, end{0};  // validity (NOTAM), 0 = n/a
  bool acked{false};
  bool manual{false};
  bool raised_this_cycle{false};
};

class AlertManager {
 public:
  /// Start a rebuild: alerts not raised again before end_cycle() disappear (manual ones stay).
  void begin_cycle();
  /// Raise or refresh an alert. A new key (or a higher severity) is queued as "new" for events.
  void raise(const std::string &key, Severity sev, const std::string &title, const std::string &text,
             const std::string &source, int64_t now, int64_t start = 0, int64_t end = 0);
  void end_cycle(int64_t now);

  void set_manual(const std::string &key, Severity sev, const std::string &title, const std::string &text,
                  int64_t now, int64_t expires);
  /// Clear one manual alert, or all manual alerts when key is empty.
  void clear_manual(const std::string &key);
  void ack_all();

  const std::vector<Alert> &items() const { return items_; }
  int count(Severity min_sev, bool unacked_only) const;
  /// Most important unacknowledged alert at or above min_sev, or nullptr.
  const Alert *top_unacked(Severity min_sev) const;
  const Alert *top() const { return items_.empty() ? nullptr : &items_.front(); }
  /// Alerts that appeared since the last call (for Home Assistant events and the buzzer).
  std::vector<Alert> take_new();

 private:
  void sort_();
  std::vector<Alert> items_;
  std::vector<Alert> new_;
  std::vector<std::pair<std::string, int64_t>> manual_expiry_;
};

struct FeedStatus {
  bool adsb_enabled{true};
  int adsb_failures{0};  // consecutive
  int adsb_last_status{0};
  bool notam_enabled{false};
  int notam_failures{0};
  int notam_last_status{0};
  bool ogn_enabled{true};
  bool ogn_connected{false};
  uint32_t ogn_down_ms{0};
};

struct AlertOptions {
  bool military_info{true};          // list ordinary military traffic as INFO
  bool air_defence_warning{true};    // fighters / tankers / AWACS as WARNING
  int64_t upcoming_window_s{24 * 3600};  // announce critical NOTAMs starting within this window
};

/// Rebuild the automatic alerts. `notams` are already filtered for relevance.
void build_alerts(AlertManager &mgr, const std::vector<Aircraft> &visible, const std::vector<Notam> &notams,
                  const Airport &ap, const FeedStatus &feeds, int64_t now, const AlertOptions &opt,
                  const std::vector<Zone> *zones = nullptr);

/// Airport state from the NOTAMs: closed now? Else the next closure start/end within the window (0 if none).
struct AirportState {
  bool closed{false};
  std::string reason;
  int64_t until{0};
  int64_t next_start{0}, next_end{0};
};
AirportState airport_state(const std::vector<Notam> &notams, const Airport &ap, int64_t now, int64_t window_s);

}  // namespace sky_radar
}  // namespace esphome
