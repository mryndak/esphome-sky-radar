#include "ogn.h"
#include "classify.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace esphome {
namespace sky_radar {

static bool digits(const char *p, int n) {
  for (int i = 0; i < n; i++)
    if (!isdigit(static_cast<unsigned char>(p[i]))) return false;
  return true;
}

// "4415.41N" -> degrees. `extra` is the !Wxy! precision digit (thousandths of a minute).
static bool parse_lat(const char *p, int extra, double &out) {
  if (!digits(p, 4) || p[4] != '.' || !digits(p + 5, 2)) return false;
  int deg = (p[0] - '0') * 10 + (p[1] - '0');
  double min = (p[2] - '0') * 10 + (p[3] - '0') + (p[5] - '0') / 10.0 + (p[6] - '0') / 100.0 + extra / 1000.0;
  out = deg + min / 60.0;
  if (p[7] == 'S') out = -out;
  else if (p[7] != 'N') return false;
  return true;
}

static bool parse_lon(const char *p, int extra, double &out) {
  if (!digits(p, 5) || p[5] != '.' || !digits(p + 6, 2)) return false;
  int deg = (p[0] - '0') * 100 + (p[1] - '0') * 10 + (p[2] - '0');
  double min = (p[3] - '0') * 10 + (p[4] - '0') + (p[6] - '0') / 10.0 + (p[7] - '0') / 100.0 + extra / 1000.0;
  out = deg + min / 60.0;
  if (p[8] == 'W') out = -out;
  else if (p[8] != 'E') return false;
  return true;
}

OgnResult parse_ogn_line(const char *line, Aircraft &out, uint32_t now_ms) {
  if (line == nullptr || !line[0]) return OgnResult::MALFORMED;
  if (line[0] == '#') return OgnResult::COMMENT;

  const char *gt = strchr(line, '>');
  const char *colon = strchr(line, ':');
  if (gt == nullptr || colon == nullptr || gt > colon) return OgnResult::MALFORMED;
  size_t name_len = static_cast<size_t>(gt - line);
  if (name_len == 0 || name_len >= sizeof(out.id)) return OgnResult::MALFORMED;

  // TOCALL: the destination field right after '>' up to ','.
  const char *tocall = gt + 1;
  if (strncmp(tocall, "OGADSB", 6) == 0) return OgnResult::DUPLICATE_ADSB;
  if (strncmp(tocall, "OGNSDR", 6) == 0 || strncmp(tocall, "OGNDVS", 6) == 0 || strncmp(tocall, "APRS", 4) == 0)
    return OgnResult::NOT_POSITION;  // receivers / weather stations

  const char *body = colon + 1;
  if (body[0] != '/' && body[0] != '@') return OgnResult::NOT_POSITION;
  body++;
  // HHMMSSh (time may be "______h" on some trackers)
  if (strlen(body) < 7 + 8 + 1 + 9 + 1 || body[6] != 'h') return OgnResult::MALFORMED;
  const char *lat_p = body + 7;
  const char *lon_p = lat_p + 9;  // 8 chars latitude + 1 symbol table char
  char sym = lon_p[9];
  (void) sym;
  const char *rest = lon_p + 10;

  // Precision extension "!Wab!" and the id token live in the comment.
  int ext_lat = 0, ext_lon = 0;
  const char *w = strstr(rest, "!W");
  if (w != nullptr && isdigit(static_cast<unsigned char>(w[2])) && isdigit(static_cast<unsigned char>(w[3])) && w[4] == '!') {
    ext_lat = w[2] - '0';
    ext_lon = w[3] - '0';
  }
  double lat, lon;
  if (!parse_lat(lat_p, ext_lat, lat) || !parse_lon(lon_p, ext_lon, lon)) return OgnResult::MALFORMED;

  const char *id = strstr(rest, " id");
  if (id == nullptr) return OgnResult::NOT_POSITION;
  id += 3;
  for (int i = 0; i < 8; i++)
    if (!isxdigit(static_cast<unsigned char>(id[i]))) return OgnResult::MALFORMED;
  char flag_hex[3] = {id[0], id[1], 0};
  unsigned flags = static_cast<unsigned>(strtoul(flag_hex, nullptr, 16));
  bool stealth = flags & 0x80, no_track = flags & 0x40;
  uint8_t ac_type = (flags >> 2) & 0x0F;
  uint8_t addr_type = flags & 0x03;
  if (stealth || no_track) return OgnResult::NO_TRACK;
  if (ac_type == 0xF) return OgnResult::NOT_POSITION;  // static object

  Aircraft a;
  a.source = Source::OGN;
  a.ogn_type = ac_type;
  a.kind = classify_ogn(ac_type);
  if (addr_type == 1) {
    // ICAO address: use the hex so that it merges with the same aircraft from ADS-B.
    memcpy(a.id, id + 2, 6);
    a.id[6] = 0;
  } else {
    memcpy(a.id, line, name_len);
    a.id[name_len] = 0;
  }
  for (char *c = a.id; *c; c++) *c = static_cast<char>(toupper(static_cast<unsigned char>(*c)));
  a.lat = lat;
  a.lon = lon;

  // Course/speed "CCC/SSS" then "/A=dddddd".
  if (digits(rest, 3) && rest[3] == '/' && digits(rest + 4, 3)) {
    int crs = atoi(rest);
    int spd = atoi(rest + 4);
    if (crs > 0 && crs <= 360) a.track = static_cast<float>(crs % 360);
    a.gs_kt = static_cast<float>(spd);
  }
  const char *alt = strstr(rest, "/A=");
  if (alt != nullptr) {
    char *end;
    long ft = strtol(alt + 3, &end, 10);
    if (end != alt + 3) a.alt_ft = static_cast<int32_t>(ft);
  }
  const char *fpm = strstr(rest, "fpm");
  if (fpm != nullptr) {
    const char *s = fpm;
    while (s > rest && (isdigit(static_cast<unsigned char>(s[-1])) || s[-1] == '+' || s[-1] == '-')) s--;
    if (s < fpm) {
      a.vs_fpm = static_cast<int16_t>(atoi(s));
      a.has_vs = true;
    }
  }
  a.seen_ms = now_ms;
  out = a;
  return OgnResult::OK;
}

void ogn_login_line(char *buf, size_t n, double lat, double lon, int radius_km, const char *app_version) {
  snprintf(buf, n, "user NOCALL pass -1 vers esphome-sky-radar %s filter r/%.4f/%.4f/%d\r\n", app_version, lat, lon,
           radius_km);
}

}  // namespace sky_radar
}  // namespace esphome
