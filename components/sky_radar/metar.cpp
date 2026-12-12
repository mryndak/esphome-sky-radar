#include "metar.h"
#include "geo.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace esphome {
namespace sky_radar {

void metar_build_filter(JsonDocument &filter) {
  filter.clear();
  JsonObject o = filter.add<JsonObject>();
  for (const char *f : {"icaoId", "obsTime", "rawOb", "fltCat", "wdir", "wspd", "wgst", "temp", "dewp", "altim"})
    o[f] = true;
}

bool parse_metar_json(JsonDocument &doc, Metar &out) {
  JsonArray arr = doc.as<JsonArray>();
  if (arr.isNull() || arr.size() == 0) return false;
  JsonObject o = arr[0];
  Metar m;
  m.obs_time = o["obsTime"] | static_cast<int64_t>(0);
  copy_str(m.raw, o["rawOb"] | "");
  copy_str(m.cat, o["fltCat"] | "");
  decode_metar_raw(m.raw, m);
  // Trust the structured fields where present (they come from the same report).
  if (o["wdir"].is<int>()) m.wdir = o["wdir"].as<int>();
  else if (o["wdir"].is<const char *>() && strcmp(o["wdir"].as<const char *>(), "VRB") == 0) m.wdir = -1;
  if (o["wspd"].is<int>()) m.wspd = o["wspd"].as<int>();
  if (o["wgst"].is<int>()) m.wgst = o["wgst"].as<int>();
  if (o["temp"].is<float>()) m.temp = static_cast<int>(std::lround(o["temp"].as<float>()));
  if (o["dewp"].is<float>()) m.dew = static_cast<int>(std::lround(o["dewp"].as<float>()));
  if (o["altim"].is<float>()) m.qnh = static_cast<int>(std::lround(o["altim"].as<float>()));
  m.valid = m.raw[0] != 0;
  out = m;
  return m.valid;
}

static bool all_digits(const char *s, size_t n) {
  for (size_t i = 0; i < n; i++)
    if (!isdigit(static_cast<unsigned char>(s[i]))) return false;
  return true;
}

static void append_token(char *dst, size_t n, const char *tok) {
  size_t len = strlen(dst);
  if (len + strlen(tok) + 2 > n) return;
  if (len) strcat(dst, " ");
  strcat(dst, tok);
}

void decode_metar_raw(const char *raw, Metar &m) {
  if (raw == nullptr) return;
  char buf[160];
  copy_str(buf, raw);
  int lowest_ceiling = -1;
  char ceiling_txt[24] = "";
  m.wx[0] = 0;
  bool seen_time = false;
  for (char *save = nullptr, *tok = strtok_r(buf, " ", &save); tok != nullptr; tok = strtok_r(nullptr, " ", &save)) {
    size_t len = strlen(tok);
    if (strcmp(tok, "RMK") == 0 || strcmp(tok, "TEMPO") == 0 || strcmp(tok, "BECMG") == 0 || strcmp(tok, "NOSIG") == 0)
      break;  // trend / remarks: not the current weather
    if (len == 7 && tok[6] == 'Z' && all_digits(tok, 6)) {
      seen_time = true;
      continue;
    }
    if (!seen_time) continue;  // METAR / station / COR before the time group
    // Wind: dddssKT, dddssGggKT, VRBssKT
    if (len >= 7 && strcmp(tok + len - 2, "KT") == 0) {
      if (strncmp(tok, "VRB", 3) == 0) m.wdir = -1;
      else if (all_digits(tok, 3)) m.wdir = atoi(std::string(tok, 3).c_str());
      m.wspd = atoi(std::string(tok + 3, 2).c_str());
      const char *g = strchr(tok, 'G');
      m.wgst = g ? atoi(g + 1) : 0;
      continue;
    }
    if (strcmp(tok, "CAVOK") == 0) {
      m.cavok = true;
      m.vis_m = 9999;
      continue;
    }
    if (len == 4 && all_digits(tok, 4)) {
      m.vis_m = atoi(tok);
      continue;
    }
    // Clouds: FEW/SCT/BKN/OVC + hhh (+ CB/TCU), VVhhh
    if (len >= 6 && (strncmp(tok, "FEW", 3) == 0 || strncmp(tok, "SCT", 3) == 0 || strncmp(tok, "BKN", 3) == 0 ||
                     strncmp(tok, "OVC", 3) == 0) &&
        all_digits(tok + 3, 3)) {
      int base = atoi(std::string(tok + 3, 3).c_str()) * 100;
      if (strstr(tok + 6, "CB") != nullptr) m.cb = true;
      bool ceiling = tok[0] == 'B' || tok[0] == 'O';
      if (ceiling && (lowest_ceiling < 0 || base < lowest_ceiling)) {
        lowest_ceiling = base;
        snprintf(ceiling_txt, sizeof(ceiling_txt), "%.3s %d ft", tok, base);
      } else if (!ceiling_txt[0] && lowest_ceiling < 0 && !m.clouds[0]) {
        snprintf(m.clouds, sizeof(m.clouds), "%.3s %d ft", tok, base);
      }
      continue;
    }
    if (strncmp(tok, "VV", 2) == 0 && len == 5 && all_digits(tok + 2, 3)) {
      lowest_ceiling = atoi(tok + 2) * 100;
      snprintf(ceiling_txt, sizeof(ceiling_txt), "VV %d ft", lowest_ceiling);
      continue;
    }
    if (strcmp(tok, "NSC") == 0 || strcmp(tok, "NCD") == 0 || strcmp(tok, "SKC") == 0 || strcmp(tok, "CLR") == 0) {
      copy_str(m.clouds, "brak chmur");
      continue;
    }
    // Temperature / dew point: M01/M03
    const char *slash = strchr(tok, '/');
    if (slash != nullptr && len <= 7 && tok[0] != 'R') {
      auto parse_t = [](const char *s, int &out) -> bool {
        bool neg = s[0] == 'M';
        if (neg) s++;
        if (!isdigit(static_cast<unsigned char>(s[0])) || !isdigit(static_cast<unsigned char>(s[1]))) return false;
        out = (s[0] - '0') * 10 + (s[1] - '0');
        if (neg) out = -out;
        return true;
      };
      int t, d;
      if (parse_t(tok, t) && parse_t(slash + 1, d)) {
        m.temp = t;
        m.dew = d;
      }
      continue;
    }
    if (tok[0] == 'Q' && len == 5 && all_digits(tok + 1, 4)) {
      m.qnh = atoi(tok + 1);
      continue;
    }
    if (tok[0] == 'A' && len == 5 && all_digits(tok + 1, 4)) {
      m.qnh = static_cast<int>(std::lround(atoi(tok + 1) / 100.0 * 33.8639));
      continue;
    }
    // Present weather: optional intensity, descriptor and phenomena, letters only.
    const char *w = tok;
    if (*w == '+' || *w == '-') w++;
    if (strncmp(w, "VC", 2) == 0) w += 2;
    bool letters = *w != 0;
    for (const char *c = w; *c; c++)
      if (!isupper(static_cast<unsigned char>(*c))) letters = false;
    if (letters && strlen(w) >= 2 && strlen(w) <= 8 && strlen(w) % 2 == 0) {
      static const char *const WX[] = {"TS", "SH", "FZ", "DZ", "RA", "SN", "SG", "PL", "GR", "GS", "UP", "BR", "FG",
                                       "FU", "VA", "DU", "SA", "HZ", "PO", "SQ", "FC", "SS", "DS", "MI", "BC", "PR",
                                       "DR", "BL"};
      bool ok = true;
      for (const char *c = w; *c && ok; c += 2) {
        bool found = false;
        for (const char *code : WX)
          if (c[0] == code[0] && c[1] == code[1]) found = true;
        ok = found;
      }
      if (ok) {
        append_token(m.wx, sizeof(m.wx), tok);
        if (strstr(w, "TS")) m.ts = true;
        if (strstr(w, "FG")) m.fog = true;
        if (strstr(w, "SN") || strstr(w, "SG") || strstr(w, "PL")) m.snow = true;
        if (strstr(w, "FZ")) m.freezing = true;
      }
    }
  }
  if (ceiling_txt[0]) copy_str(m.clouds, ceiling_txt);
  if (m.cavok && !m.clouds[0]) copy_str(m.clouds, "CAVOK");

  if (!m.cat[0]) {
    // ICAO-ish categories as used by aviationweather.gov (ceiling ft, visibility m).
    int ceil = lowest_ceiling < 0 ? 99999 : lowest_ceiling;
    int vis = m.vis_m < 0 ? 9999 : m.vis_m;
    const char *cat = "VFR";
    if (ceil < 500 || vis < 1600) cat = "LIFR";
    else if (ceil < 1000 || vis < 4800) cat = "IFR";
    else if (ceil <= 3000 || vis <= 8000) cat = "MVFR";
    copy_str(m.cat, cat);
  }
}

int runway_for_wind(const Airport &ap, const Metar &m, float *headwind, float *crosswind) {
  if (!m.valid || m.wdir < 0 || ap.runway_ends.empty()) return -1;
  int best = -1;
  double best_head = -1e9;
  for (size_t i = 0; i < ap.runway_ends.size(); i++) {
    double rel = angle_diff(m.wdir, ap.runway_ends[i].heading) * DEG2RAD;
    double head = m.wspd * std::cos(rel);
    if (head > best_head) {
      best_head = head;
      best = static_cast<int>(i);
      if (headwind) *headwind = static_cast<float>(head);
      if (crosswind) *crosswind = static_cast<float>(m.wspd * std::sin(rel));
    }
  }
  if (m.wspd < 3) return -1;  // calm: no preference
  return best;
}

}  // namespace sky_radar
}  // namespace esphome
