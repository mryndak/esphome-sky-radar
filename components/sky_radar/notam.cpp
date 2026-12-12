#include "notam.h"
#include "geo.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace esphome {
namespace sky_radar {

static const int64_t PERM_END = 4102444800LL;  // 2100-01-01

void notam_build_filter(JsonDocument &filter) {
  filter.clear();
  for (const char *f : {"id", "location", "Qcode", "message", "all", "startdate", "enddate"}) filter[f] = true;
}

int64_t make_epoch_utc(int y, int m, int d, int hh, int mm, int ss) {
  // Howard Hinnant's days_from_civil.
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  const int64_t days = era * 146097 + static_cast<int64_t>(doe) - 719468;
  return days * 86400 + hh * 3600 + mm * 60 + ss;
}

int64_t parse_iso8601(const char *s) {
  if (s == nullptr) return 0;
  int y, mo, d, h = 0, mi = 0, se = 0;
  if (sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d", &y, &mo, &d, &h, &mi, &se) < 3) {
    // ICAO "YYMMDDHHMM" (B/C fields) as a fallback.
    if (strlen(s) >= 10 && isdigit(static_cast<unsigned char>(s[0]))) {
      if (sscanf(s, "%2d%2d%2d%2d%2d", &y, &mo, &d, &h, &mi) == 5) return make_epoch_utc(2000 + y, mo, d, h, mi, 0);
    }
    return 0;
  }
  if (y < 1970 || mo < 1 || mo > 12 || d < 1 || d > 31) return 0;
  return make_epoch_utc(y, mo, d, h, mi, se);
}

bool parse_q_line(const char *all, Notam &n) {
  if (all == nullptr) return false;
  const char *q = strstr(all, "Q)");
  if (q == nullptr) return false;
  q += 2;
  while (*q == ' ') q++;
  // FIR/QCODE/TRAFFIC/PURPOSE/SCOPE/LOWER/UPPER/COORDS
  char fields[8][24] = {};
  int f = 0, k = 0;
  for (const char *p = q; *p && *p != '\n' && *p != '\r' && f < 8; p++) {
    if (*p == '/') {
      f++;
      k = 0;
      continue;
    }
    if (*p == ' ' && f == 7 && k > 0) break;  // "A)" follows on the same line
    if (*p == ' ') continue;
    if (k < 23) fields[f][k++] = *p;
  }
  if (f < 7) return false;
  if (!n.qcode[0] && fields[1][0] == 'Q' && strlen(fields[1]) == 5) copy_str(n.qcode, fields[1] + 1);
  // 5007N02201E005 : ddmmN dddmmE rrr(NM)
  const char *c = fields[7];
  if (strlen(c) >= 14 && (c[4] == 'N' || c[4] == 'S') && (c[10] == 'E' || c[10] == 'W')) {
    int lat_d = (c[0] - '0') * 10 + (c[1] - '0'), lat_m = (c[2] - '0') * 10 + (c[3] - '0');
    int lon_d = (c[5] - '0') * 100 + (c[6] - '0') * 10 + (c[7] - '0'), lon_m = (c[8] - '0') * 10 + (c[9] - '0');
    n.q_lat = lat_d + lat_m / 60.0;
    if (c[4] == 'S') n.q_lat = -n.q_lat;
    n.q_lon = lon_d + lon_m / 60.0;
    if (c[10] == 'W') n.q_lon = -n.q_lon;
    n.q_radius_nm = static_cast<float>(atoi(c + 11));
    n.has_area = true;
  }
  return true;
}

static bool contains(const char *hay, const char *needle) { return hay != nullptr && strstr(hay, needle) != nullptr; }

void classify_notam(Notam &n, const char *airport_icao, bool single_runway) {
  const char *q = n.qcode;
  const char *t = n.text;
  bool at_airport = airport_icao != nullptr && strcmp(n.location, airport_icao) == 0;
  char subj[3] = {q[0], q[0] ? q[1] : '\0', '\0'};
  const char *cond = strlen(q) >= 4 ? q + 2 : "";

  n.category = NotamCategory::OTHER;
  n.severity = Severity::INFO;
  copy_str(n.title, "Informacja");

  bool closed = strcmp(cond, "LC") == 0 || contains(t, " CLSD") || contains(t, "CLOSED");
  if ((strcmp(subj, "FA") == 0 && strcmp(cond, "LC") == 0) || contains(t, "AD CLSD") ||
      contains(t, "AERODROME CLOSED") || contains(t, "AIRPORT CLOSED")) {
    n.category = NotamCategory::AERODROME_CLOSED;
    n.severity = Severity::CRITICAL;
    copy_str(n.title, "Lotnisko zamknięte");
  } else if ((strcmp(subj, "MR") == 0 && strcmp(cond, "LC") == 0) ||
             (contains(t, "RWY") && contains(t, "CLSD") && !contains(t, "TWY"))) {
    n.category = NotamCategory::RUNWAY_CLOSED;
    n.severity = (single_runway && at_airport) ? Severity::CRITICAL : Severity::WARNING;
    copy_str(n.title, "Pas zamknięty");
  } else if (subj[0] == 'A' && closed) {
    n.category = NotamCategory::AIRSPACE_CLOSED;
    n.severity = Severity::CRITICAL;
    copy_str(n.title, "Przestrzeń zamknięta");
  } else if (strcmp(subj, "FA") == 0 && (strcmp(cond, "LT") == 0 || strcmp(cond, "AP") == 0 || strcmp(cond, "LX") == 0)) {
    n.category = NotamCategory::AERODROME_LIMITED;
    n.severity = Severity::WARNING;
    copy_str(n.title, "Ograniczenia lotniska");
  } else if (subj[0] == 'R' && (subj[1] == 'T' || subj[1] == 'R' || subj[1] == 'P' || subj[1] == 'D' || subj[1] == 'A' || subj[1] == 'M')) {
    n.category = NotamCategory::RESTRICTED_AREA;
    n.severity = subj[1] == 'P' || subj[1] == 'T' ? Severity::WARNING : Severity::INFO;
    copy_str(n.title, subj[1] == 'P' ? "Strefa zakazana" : subj[1] == 'D' ? "Strefa niebezpieczna" : "Strefa ograniczeń");
  } else if (contains(t, "GNSS") || contains(t, "GPS") || strcmp(subj, "GA") == 0 || strcmp(subj, "GW") == 0) {
    n.category = NotamCategory::GNSS;
    n.severity = Severity::WARNING;
    copy_str(n.title, "Zakłócenia GNSS");
  } else if (contains(t, "MIL ACT") || contains(t, "MILITARY") || contains(t, "STATE SECURITY") ||
             (subj[0] == 'W' && (subj[1] == 'M' || subj[1] == 'E' || subj[1] == 'B'))) {
    n.category = NotamCategory::MILITARY_ACTIVITY;
    n.severity = Severity::WARNING;
    copy_str(n.title, "Działania wojskowe");
  } else if (strcmp(subj, "WU") == 0 || contains(t, "UAS") || contains(t, "DRONE")) {
    n.category = NotamCategory::DRONES;
    n.severity = Severity::INFO;
    copy_str(n.title, "Loty dronów");
  } else if (subj[0] == 'I' || subj[0] == 'N') {
    n.category = NotamCategory::NAVAID;
    copy_str(n.title, "Pomoce nawigacyjne");
  } else if (subj[0] == 'L') {
    n.category = NotamCategory::LIGHTING;
    copy_str(n.title, "Oświetlenie");
  } else if (subj[0] == 'O') {
    n.category = NotamCategory::OBSTACLE;
    copy_str(n.title, "Przeszkoda");
  }
  // "Unplanned military activity" next to the airport is how the 2025 closures of EPRZ were announced.
  if (n.category == NotamCategory::AERODROME_CLOSED && (contains(t, "MIL") || contains(t, "STATE SECURITY")))
    copy_str(n.title, "Lotnisko zamknięte (wojsko)");
}

static void flatten_text(char *dst, size_t n, const char *src) {
  size_t k = 0;
  bool space = false;
  for (const char *p = src; p && *p && k + 1 < n; p++) {
    char c = *p;
    if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    if (c == ' ') {
      if (space || k == 0) continue;
      space = true;
    } else {
      space = false;
    }
    dst[k++] = c;
  }
  while (k > 0 && dst[k - 1] == ' ') k--;
  dst[k] = 0;
}

bool notam_from_json(JsonObject o, Notam &n) {
  n = Notam();
  copy_str(n.id, o["id"] | "");
  copy_str(n.location, o["location"] | "");
  copy_str(n.qcode, o["Qcode"] | "");
  const char *all = o["all"] | "";
  const char *msg = o["message"] | "";
  if (!msg[0]) {
    // Take the E) field from the full text.
    const char *e = strstr(all, "E)");
    msg = e ? e + 2 : all;
  }
  flatten_text(n.text, sizeof(n.text), msg);
  // Cut the text at "F)" / "G)" / "CREATED:" if we took it from the full NOTAM.
  for (const char *stop : {" F) ", " G) ", " CREATED:"}) {
    char *s = strstr(n.text, stop);
    if (s) *s = 0;
  }
  parse_q_line(all, n);
  n.has_schedule = strstr(all, "D)") != nullptr;
  n.start = parse_iso8601(o["startdate"] | "");
  const char *end = o["enddate"] | "";
  n.end = (end[0] == 0 || strncmp(end, "PERM", 4) == 0) ? PERM_END : parse_iso8601(end);
  if (n.end == 0) n.end = PERM_END;
  return n.id[0] || n.text[0];
}

bool notam_relevant(Notam &n, const char *airport_icao, bool single_runway, double lat, double lon, float range_km,
                    int64_t now) {
  classify_notam(n, airport_icao, single_runway);
  if (now > 0 && n.end <= now) return false;
  bool at_airport = airport_icao != nullptr && strcmp(n.location, airport_icao) == 0;
  if (at_airport || !n.has_area) return true;
  if (n.q_radius_nm >= 999) {
    // FIR-wide NOTAMs: only closures, GNSS interference and military activity are worth showing.
    return n.category == NotamCategory::AIRSPACE_CLOSED || n.category == NotamCategory::GNSS ||
           n.category == NotamCategory::MILITARY_ACTIVITY;
  }
  double d = distance_km(lat, lon, n.q_lat, n.q_lon);
  return d <= range_km + n.q_radius_nm * NM_KM;
}

void notam_keep(std::vector<Notam> &list, const Notam &n, size_t max_count) {
  if (list.size() < max_count) {
    list.push_back(n);
    return;
  }
  size_t worst = 0;
  for (size_t i = 1; i < list.size(); i++)
    if (list[i].severity < list[worst].severity) worst = i;
  if (list[worst].severity < n.severity) list[worst] = n;
}

}  // namespace sky_radar
}  // namespace esphome
