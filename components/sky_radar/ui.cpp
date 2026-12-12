// Drawing of the five screens on a 240x320 display. All coordinates follow layout.h.

#include "sky_radar.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "esphome/core/hal.h"

#include "geo.h"
#include "layout.h"
#include "metar.h"
#include "notam.h"

namespace esphome {
namespace sky_radar {

using display::Display;
using display::TextAlign;
using namespace layout;

// Palette (see docs: colours per aircraft kind).
// High-contrast palette for a TN panel: pure black ground, light text, distinct hues per traffic kind
// (contrast against black: text 21, secondary 12.9, hints 8.5, ring labels 11.6, rings 3.3).
static const Color C_BG(0, 0, 0);
static const Color C_PANEL(17, 24, 39);
static const Color C_BORDER(55, 65, 81);
static const Color C_ROW_LINE(31, 41, 55);
static const Color C_TEXT(255, 255, 255);
static const Color C_DIM(195, 204, 214);
static const Color C_FAINT(154, 166, 178);
static const Color C_GRID(42, 107, 80);
static const Color C_GRID_OUT(79, 156, 121);
static const Color C_GRID_TXT(134, 208, 173);
static const Color C_RUNWAY(229, 231, 235);
static const Color C_RED(255, 77, 77);
static const Color C_RED_BG(185, 28, 28);
static const Color C_ORANGE(255, 154, 60);
static const Color C_ORANGE_BG(120, 53, 15);
static const Color C_ORANGE_TXT(255, 224, 178);
static const Color C_VS_DOWN(255, 138, 138);
static const Color C_OK(34, 197, 94);
static const Color C_GREEN(74, 222, 128);
static const Color C_GREEN_BG(20, 83, 45);
static const Color C_BLUE_BG(12, 74, 110);
static const Color C_BLUE_TXT(125, 211, 252);
static const Color C_SEL(255, 255, 255);

static Color kind_color(const Aircraft &a) {
  if (a.emergency != Emergency::NONE) return C_RED;
  switch (a.kind) {
    case Kind::AIRLINE:
      return Color(56, 225, 255);
    case Kind::GA:
      return Color(163, 230, 53);
    case Kind::HELI:
      return Color(255, 107, 213);
    case Kind::GLIDER:
      return Color(255, 225, 77);
    case Kind::PARA:
    case Kind::BALLOON:
      return Color(255, 154, 60);
    case Kind::MILITARY:
      return Color(183, 156, 255);
    default:
      return Color(209, 217, 224);
  }
}

static std::string fmt_alt(int32_t ft, bool on_ground) {
  char b[12];
  if (on_ground) return "ziemia";
  if (ft == ALT_UNKNOWN) return "?";
  if (ft >= 6500)
    snprintf(b, sizeof(b), "FL%03d", static_cast<int>((ft + 50) / 100));
  else
    snprintf(b, sizeof(b), "%d", static_cast<int>(ft));
  return b;
}

/// "21,4" style decimal (Polish comma).
static std::string fmt_km(float km) {
  char b[12];
  if (km < 100)
    snprintf(b, sizeof(b), "%.1f", km);
  else
    snprintf(b, sizeof(b), "%.0f", km);
  for (char *c = b; *c; c++)
    if (*c == '.') *c = ',';
  return b;
}

static int text_width(Display &it, display::BaseFont *f, const char *s) {
  int x1, y1, w, h;
  it.get_text_bounds(0, 0, s, f, TextAlign::TOP_LEFT, &x1, &y1, &w, &h);
  return w;
}

/// Print, shortening the text with ".." so that it fits max_w pixels.
static void print_fit(Display &it, int x, int y, display::BaseFont *f, Color c, TextAlign align, const char *s,
                      int max_w) {
  if (text_width(it, f, s) <= max_w) {
    it.print(x, y, f, c, align, s);
    return;
  }
  std::string t(s);
  while (t.size() > 1) {
    t.pop_back();
    // Do not cut a UTF-8 sequence in half.
    while (!t.empty() && (static_cast<unsigned char>(t.back()) & 0xC0) == 0x80) t.pop_back();
    if (!t.empty() && (static_cast<unsigned char>(t.back()) & 0xC0) == 0xC0) t.pop_back();
    std::string candidate = t + "..";
    if (text_width(it, f, candidate.c_str()) <= max_w) {
      it.print(x, y, f, c, align, candidate.c_str());
      return;
    }
  }
}

/// Word-wrap into at most max_lines lines; returns the number of lines printed.
static int print_wrapped(Display &it, int x, int y, display::BaseFont *f, Color c, const std::string &s, int max_w,
                         int line_h, int max_lines) {
  int lines = 0;
  size_t pos = 0;
  while (pos < s.size() && lines < max_lines) {
    size_t best = std::string::npos;
    size_t next = pos;
    while (true) {
      size_t sp = s.find(' ', next);
      std::string cand = s.substr(pos, (sp == std::string::npos ? s.size() : sp) - pos);
      if (text_width(it, f, cand.c_str()) > max_w) break;
      best = sp == std::string::npos ? s.size() : sp;
      if (sp == std::string::npos) break;
      next = sp + 1;
    }
    if (best == std::string::npos) best = std::min(s.size(), s.find(' ', pos) == std::string::npos ? s.size() : s.find(' ', pos));
    std::string line = s.substr(pos, best - pos);
    if (lines == max_lines - 1 && best < s.size()) line += "..";
    print_fit(it, x, y + lines * line_h, f, c, TextAlign::TOP_LEFT, line.c_str(), max_w);
    lines++;
    pos = best;
    while (pos < s.size() && s[pos] == ' ') pos++;
  }
  return lines;
}

/// Small vertical-speed arrow drawn as a triangle (fonts may lack arrow glyphs).
static void vs_arrow(Display &it, int x, int y, int vs, Color c) {
  if (vs > 300)
    it.filled_triangle(x, y + 7, x + 6, y + 7, x + 3, y + 1, c);
  else if (vs < -300)
    it.filled_triangle(x, y + 1, x + 6, y + 1, x + 3, y + 7, c);
}

/// Right-pointing arrow between route airports.
static void route_arrow(Display &it, int x, int y, int len, Color c) {
  it.horizontal_line(x, y, len, c);
  it.filled_triangle(x + len, y, x + len - 4, y - 3, x + len - 4, y + 3, c);
}

static void dashed_line(Display &it, int x1, int y1, int x2, int y2, Color c) {
  const int dx = x2 - x1, dy = y2 - y1;
  const int steps = std::max(std::abs(dx), std::abs(dy));
  for (int i = 0; i < steps; i += 5) {
    int j = std::min(i + 2, steps);
    it.line(x1 + dx * i / steps, y1 + dy * i / steps, x1 + dx * j / steps, y1 + dy * j / steps, c);
  }
}

/// Text on a solid black box (1 px margin): stays readable over rings, zones and the sweep.
void SkyRadar::label_box_(Display &it, int x, int y, display::BaseFont *f, Color c, TextAlign align, const char *s) {
  int x1, y1, w, h;
  it.get_text_bounds(x, y, s, f, align, &x1, &y1, &w, &h);
  it.filled_rectangle(x1 - 1, y1, w + 2, h, C_BG);
  it.print(x, y, f, c, align, s);
}

bool SkyRadar::banner_visible_() const {
  return screen_ != SCREEN_ALERTS && alerts_.top_unacked(Severity::WARNING) != nullptr;
}

// ------------------------------------------------------------------ entry

void SkyRadar::draw(Display &it) {
  if (f_small_ == nullptr || f_medium_ == nullptr || f_large_ == nullptr || f_xlarge_ == nullptr) return;
  std::lock_guard<std::mutex> lock(mutex_);
  it.fill(C_BG);
  switch (screen_) {
    case SCREEN_RADAR:
      draw_radar_(it);
      break;
    case SCREEN_LIST:
      draw_list_(it);
      break;
    case SCREEN_DETAILS:
      draw_details_(it);
      break;
    case SCREEN_AIRPORT:
      draw_airport_(it);
      break;
    case SCREEN_ALERTS:
      draw_alerts_(it);
      break;
    default:
      break;
  }
  draw_status_bar_(it);
  if (banner_visible_()) draw_banner_(it);
}

void SkyRadar::draw_status_bar_(Display &it) {
  it.filled_rectangle(0, 0, W, STATUS_H, C_PANEL);
  it.horizontal_line(0, STATUS_H, W, C_BORDER);
  if (time_ != nullptr && time_->now().is_valid()) {
    std::string hm = time_->now().strftime("%H:%M");
    it.print(4, STATUS_H / 2, f_medium_, C_TEXT, TextAlign::CENTER_LEFT, hm.c_str());
  }
  char title[32];
  if (screen_ == SCREEN_RADAR)
    snprintf(title, sizeof(title), "RADAR · %.0f km", range_km_);
  else if (screen_ == SCREEN_LIST)
    snprintf(title, sizeof(title), "LOTY · %d", traffic_.count_visible());
  else if (screen_ == SCREEN_AIRPORT)
    snprintf(title, sizeof(title), "LOTNISKO · %s", airport_.icao.c_str());
  else if (screen_ == SCREEN_ALERTS)
    snprintf(title, sizeof(title), "ALERTY · %d", static_cast<int>(alerts_.items().size()));
  else
    snprintf(title, sizeof(title), "SZCZEGÓŁY");
  it.print(W / 2, STATUS_H / 2, f_small_, C_DIM, TextAlign::CENTER, title);

  // Page dots: which screen of five.
  for (int i = 0; i < SCREEN_COUNT; i++) {
    int x = 168 + i * 5;
    if (i == screen_)
      it.filled_circle(x, STATUS_H - 4, 1, C_TEXT);
    else
      it.draw_pixel_at(x, STATUS_H - 4, C_FAINT);
  }
  // Feed health dot.
  Color feed = adsb_ok_ ? (millis() - last_adsb_ok_ms_ < 30000 ? C_OK : Color(255, 225, 77)) : C_RED;
  it.filled_circle(200, STATUS_H / 2 - 1, 3, feed);
  // Alert triangle with count.
  int n = alerts_.count(Severity::WARNING, true);
  if (n > 0) {
    Color c = alerts_.top_unacked(Severity::CRITICAL) ? C_RED : C_ORANGE;
    if (alerts_.top_unacked(Severity::CRITICAL) && (millis() / 500) % 2) c = C_RED_BG;
    it.filled_triangle(226, 2, 235, 18, 217, 18, c);
    char b[4];
    snprintf(b, sizeof(b), "%d", std::min(n, 9));
    it.print(226, 12, f_small_, C_BG, TextAlign::CENTER, b, c);
  }
}

void SkyRadar::draw_banner_(Display &it) {
  const Alert *a = alerts_.top_unacked(Severity::WARNING);
  if (a == nullptr) return;
  const bool crit = a->severity == Severity::CRITICAL;
  it.filled_rectangle(0, BANNER_Y, W, BANNER_H, crit ? C_RED_BG : C_ORANGE_BG);
  std::string t = a->title;
  if (a->start > 0 && a->start > epoch_now_()) t += " " + fmt_time_(a->start) + "–" + fmt_time_(a->end);
  print_fit(it, 5, BANNER_Y + BANNER_H / 2, f_small_, crit ? Color(255, 255, 255) : C_ORANGE_TXT,
            TextAlign::CENTER_LEFT, t.c_str(), W - 10);
}

void SkyRadar::draw_footer_(Display &it, const char *hint) {
  it.filled_rectangle(0, FOOTER_Y, W, H - FOOTER_Y, C_PANEL);
  it.horizontal_line(0, FOOTER_Y, W, C_BORDER);
  it.print(W / 2, FOOTER_Y + (H - FOOTER_Y) / 2, f_small_, C_FAINT, TextAlign::CENTER, hint, C_PANEL);
}

// ------------------------------------------------------------------ radar

void SkyRadar::draw_aircraft_icon_(Display &it, const Aircraft &a, int x, int y, Color c) {
  if (a.kind == Kind::HELI) {
    it.filled_circle(x, y, 3, c);
    it.line(x - 6, y - 4, x + 6, y + 4, c);
    it.line(x - 6, y + 4, x + 6, y - 4, c);
    return;
  }
  if (a.kind == Kind::PARA || a.kind == Kind::BALLOON) {
    it.filled_circle(x, y - 2, 3, c);
    it.line(x, y + 1, x, y + 5, c);
    return;
  }
  if (a.track < 0) {
    it.filled_rectangle(x - 3, y - 3, 7, 7, c);
    return;
  }
  const double th = a.track * DEG2RAD, cs = std::cos(th), sn = std::sin(th);
  auto rot = [&](double px, double py, int &ox, int &oy) {
    ox = x + static_cast<int>(std::lround(px * cs - py * sn));
    oy = y + static_cast<int>(std::lround(px * sn + py * cs));
  };
  if (a.kind == Kind::GLIDER) {
    // Long wings + fuselage.
    int x1, y1, x2, y2, x3, y3, x4, y4;
    rot(-8, 0, x1, y1);
    rot(8, 0, x2, y2);
    rot(0, -3, x3, y3);
    rot(0, 6, x4, y4);
    it.line(x1, y1, x2, y2, c);
    it.line(x3, y3, x4, y4, c);
    rot(-3, 6, x1, y1);
    rot(3, 6, x2, y2);
    it.line(x1, y1, x2, y2, c);
    return;
  }
  const double s = a.kind == Kind::GA ? 0.85 : 1.0;
  int nx, ny, rx, ry, tx, ty, lx, ly;
  rot(0, -7 * s, nx, ny);
  rot(5 * s, 6 * s, rx, ry);
  rot(0, 3 * s, tx, ty);
  rot(-5 * s, 6 * s, lx, ly);
  it.filled_triangle(nx, ny, rx, ry, tx, ty, c);
  it.filled_triangle(nx, ny, tx, ty, lx, ly, c);
}

// Rotating beam with a fading afterglow, drawn under the grid and the traffic.
void SkyRadar::draw_sweep_(Display &it, float angle) {
  const int cx = RADAR_CX, cy = RADAR_CY, r = RADAR_R - 1;
  auto pt = [&](float deg, int &x, int &y) {
    const float a = deg * static_cast<float>(DEG2RAD);
    x = cx + static_cast<int>(std::lround(r * std::sin(a)));
    y = cy - static_cast<int>(std::lround(r * std::cos(a)));
  };
  // 12 wedges of 4 degrees behind the beam, from bright to background.
  const int steps = 12;
  for (int k = steps - 1; k >= 0; k--) {
    const float a1 = angle - (k + 1) * 4.0f, a2 = angle - k * 4.0f;
    const float f = 1.0f - static_cast<float>(k) / steps;  // 1 next to the beam
    const Color c(static_cast<uint8_t>(11 * f * f), static_cast<uint8_t>(53 * f * f), static_cast<uint8_t>(48 * f * f));
    int x1, y1, x2, y2;
    pt(a1, x1, y1);
    pt(a2, x2, y2);
    it.filled_triangle(cx, cy, x1, y1, x2, y2, c);
  }
  int bx, by;
  pt(angle, bx, by);
  it.line(cx, cy, bx, by, Color(94, 234, 212));
}

// Reserved airspace outlines, clipped to the radar circle: red for R / ADHOC / D, amber for the rest;
// dim while only planned.
void SkyRadar::draw_zones_(Display &it) {
  const int64_t now = epoch_now_();
  const long r2 = static_cast<long>(RADAR_R) * RADAR_R;
  for (const Zone &z : zones_) {
    if (z.n < 3) continue;
    const bool hard = strcmp(z.type, "R") == 0 || strcmp(z.type, "ADHOC") == 0 || strcmp(z.type, "D") == 0;
    const bool active = zone_active(z, now);
    Color c = hard ? (active ? Color(220, 60, 60) : Color(110, 40, 40)) : (active ? Color(200, 140, 40) : Color(95, 75, 30));
    int px = 0, py = 0;
    for (int k = 0; k <= z.n; k++) {
      int x, y;
      radar_project(home_lat_, home_lon_, range_km_, z.lat[k % z.n], z.lon[k % z.n], x, y);
      if (k > 0) {
        // Plot the segment point by point, skipping what falls outside the circle (2 px dashes when planned).
        const int dx = x - px, dy = y - py;
        const int steps = std::min(600, std::max(std::abs(dx), std::abs(dy)));
        for (int i = 0; i <= steps; i++) {
          if (!active && (i / 2) % 2) continue;
          const int qx = px + (steps ? dx * i / steps : 0), qy = py + (steps ? dy * i / steps : 0);
          const long ex = qx - RADAR_CX, ey = qy - RADAR_CY;
          if (ex * ex + ey * ey <= r2) it.draw_pixel_at(qx, qy, c);
        }
      }
      px = x;
      py = y;
    }
  }
}

void SkyRadar::draw_radar_(Display &it) {
  const int cx = RADAR_CX, cy = RADAR_CY, r = RADAR_R;
  const bool sweep_on = sweep_ && display_ != nullptr;
  const float sweep_angle =
      sweep_on ? 360.0f * static_cast<float>(millis() % sweep_period_ms_) / static_cast<float>(sweep_period_ms_) : 0;
  if (sweep_on) draw_sweep_(it, sweep_angle);
  // Rings at round distances (e.g. 10/20/30 km inside a 40 km outer ring), outer ring = range.
  static const float NICE[] = {1, 2, 2.5f, 5, 10, 20, 25, 50};
  float ring_step = NICE[0];
  for (float s : NICE)
    if (range_km_ / s >= 2.5f) ring_step = s;
  char b[16];
  for (float d = ring_step; d < range_km_ - 0.01f; d += ring_step) {
    const int rr = static_cast<int>(std::lround(r * d / range_km_));
    it.circle(cx, cy, rr, C_GRID);
  }
  it.circle(cx, cy, r, C_GRID_OUT);
  dashed_line(it, cx, cy - r, cx, cy + r, C_GRID);
  dashed_line(it, cx - r, cy, cx + r, cy, C_GRID);
  // Ring distances on a black backing so the dashed axis and the sweep never cut through them.
  for (float d = ring_step; d < range_km_ - 0.01f; d += ring_step) {
    const int rr = static_cast<int>(std::lround(r * d / range_km_));
    snprintf(b, sizeof(b), "%g", d);
    label_box_(it, cx + 2, cy - rr + 1, f_small_, C_GRID_TXT, TextAlign::TOP_LEFT, b);
  }
  it.print(cx, cy - r - 1, f_small_, C_GRID_TXT, TextAlign::BOTTOM_CENTER, "N");
  it.horizontal_line(cx - 4, cy, 9, C_TEXT);
  it.line(cx, cy - 4, cx, cy + 4, C_TEXT);

  draw_zones_(it);

  // Airport and runway(s) with the extended centre line of the runway in use.
  for (size_t i = 0; i + 1 < airport_.runway_ends.size(); i += 2) {
    int x1, y1, x2, y2;
    bool v1 = radar_project(home_lat_, home_lon_, range_km_, airport_.runway_ends[i].lat, airport_.runway_ends[i].lon, x1, y1);
    bool v2 = radar_project(home_lat_, home_lon_, range_km_, airport_.runway_ends[i + 1].lat,
                            airport_.runway_ends[i + 1].lon, x2, y2);
    if (!v1 && !v2) continue;
    if (x1 == x2 && y1 == y2) x2++;
    it.line(x1, y1 - 1, x2, y2 - 1, C_RUNWAY);
    it.line(x1, y1, x2, y2, C_RUNWAY);
    it.line(x1, y1 + 1, x2, y2 + 1, C_RUNWAY);
    it.print((x1 + x2) / 2, std::min(y1, y2) - 3, f_small_, C_RUNWAY, TextAlign::BOTTOM_CENTER, airport_.icao.c_str());
  }

  // Trails first, then symbols and labels.
  const auto &vis = traffic_.visible();
  for (const Aircraft &a : vis) {
    Color c = kind_color(a);
    for (int k = 1; k < a.trail_n; k++) {
      int x, y;
      if (radar_project(home_lat_, home_lon_, range_km_, a.trail_lat[k], a.trail_lon[k], x, y)) it.draw_pixel_at(x, y, c);
    }
  }
  const bool blink = (millis() / 500) % 2;
  int labelled = 0;
  for (const Aircraft &a : vis) {
    int x, y;
    if (!radar_project(home_lat_, home_lon_, range_km_, a.lat, a.lon, x, y)) continue;
    Color c = kind_color(a);
    if (a.emergency != Emergency::NONE && blink) c = Color(255, 255, 255);
    if (sweep_on) {
      // "Echo": a halo that fades during the first ~40 degrees after the beam has passed.
      const float behind = std::fmod(sweep_angle - static_cast<float>(a.bearing) + 720.0f, 360.0f);
      if (behind < 40.0f) {
        const float f = 1.0f - behind / 40.0f;
        it.circle(x, y, 9 - static_cast<int>(3 * f), Color(static_cast<uint8_t>(20 + 74 * f),
                                                          static_cast<uint8_t>(60 + 174 * f),
                                                          static_cast<uint8_t>(50 + 162 * f)));
      }
    }
    draw_aircraft_icon_(it, a, x, y, c);
    const bool sel = strcmp(a.id, selected_id_) == 0;
    if (sel) {
      it.line(x - 10, y - 10, x - 6, y - 10, C_SEL);
      it.line(x - 10, y - 10, x - 10, y + 10, C_SEL);
      it.line(x - 10, y + 10, x - 6, y + 10, C_SEL);
      it.line(x + 10, y - 10, x + 6, y - 10, C_SEL);
      it.line(x + 10, y - 10, x + 10, y + 10, C_SEL);
      it.line(x + 10, y + 10, x + 6, y + 10, C_SEL);
    }
    // Labels for the selected one and the eight nearest.
    if (sel || labelled < 8) {
      labelled++;
      const bool left = x > W - 60;
      const int lx = left ? x - 9 : x + 9;
      const TextAlign al = left ? TextAlign::TOP_RIGHT : TextAlign::TOP_LEFT;
      // Black backing: labels stay readable over rings, zones and the sweep.
      label_box_(it, lx, y - 13, f_medium_, kind_color(a), al, a.label());
      std::string alt = fmt_alt(a.alt_ft, a.on_ground);
      label_box_(it, lx, y + 2, f_small_, C_DIM, al, alt.c_str());
    }
  }
  draw_radar_panel_(it, selected_locked_());
}

void SkyRadar::draw_radar_panel_(Display &it, const Aircraft *a) {
  it.filled_rectangle(0, PANEL_Y, W, H - PANEL_Y, C_PANEL);
  it.horizontal_line(0, PANEL_Y, W, C_BORDER);
  if (a == nullptr) {
    it.print(W / 2, PANEL_Y + 18, f_medium_, C_DIM, TextAlign::CENTER, "Brak lotów w zasięgu");
    it.print(W / 2, PANEL_Y + 38, f_small_, C_FAINT, TextAlign::CENTER, "przesuń w lewo/prawo: inne widoki");
    return;
  }
  const Color c = kind_color(*a);
  it.filled_rectangle(0, PANEL_Y, 4, H - PANEL_Y, c);
  it.print(8, PANEL_Y + 3, f_large_, c, TextAlign::TOP_LEFT, a->label());
  char b[48];
  snprintf(b, sizeof(b), "%s%s%s", a->type, a->type[0] && a->reg[0] ? " · " : "", a->reg);
  if (!b[0]) copy_str(b, kind_name(a->kind));
  print_fit(it, 100, PANEL_Y + 6, f_small_, C_DIM, TextAlign::TOP_LEFT, b, 64);
  if (a->phase != Phase::NONE) {
    char ph[24];
    snprintf(ph, sizeof(ph), "%s%s%s", phase_name(a->phase), a->runway >= 0 ? " " : "",
             a->runway >= 0 ? airport_.runway_ends[a->runway].name.c_str() : "");
    it.filled_rectangle(166, PANEL_Y + 4, 70, 14, a->phase == Phase::DEPARTURE ? C_GREEN_BG : C_BLUE_BG);
    print_fit(it, 201, PANEL_Y + 11, f_small_, a->phase == Phase::DEPARTURE ? C_GREEN : C_BLUE_TXT, TextAlign::CENTER,
              ph, 66);
  }
  // Route.
  const RouteInfo *r = a->callsign[0] ? routes_.find(a->callsign) : nullptr;
  int y2 = PANEL_Y + 25;
  if (r != nullptr && r->known) {
    it.print(8, y2, f_medium_, C_TEXT, TextAlign::TOP_LEFT, r->from_iata);
    int w = text_width(it, f_medium_, r->from_iata);
    route_arrow(it, 8 + w + 4, y2 + 7, 14, C_DIM);
    it.print(8 + w + 22, y2, f_medium_, C_TEXT, TextAlign::TOP_LEFT, r->to_iata);
    char cities[52];
    snprintf(cities, sizeof(cities), "%s – %s", r->from_city, r->to_city);
    print_fit(it, 90, y2 + 2, f_small_, C_DIM, TextAlign::TOP_LEFT, cities, W - 94);
  } else {
    it.print(8, y2, f_small_, C_DIM, TextAlign::TOP_LEFT, a->source == Source::OGN ? "OGN / FLARM" : kind_name(a->kind));
  }
  // Numbers.
  const int y3 = PANEL_Y + 43;
  std::string alt = fmt_alt(a->alt_ft, a->on_ground);
  if (!a->on_ground && a->alt_ft != ALT_UNKNOWN && a->alt_ft < 6500) alt += " ft";
  it.print(8, y3, f_medium_, C_TEXT, TextAlign::TOP_LEFT, alt.c_str());
  int x = 8 + text_width(it, f_medium_, alt.c_str()) + 4;
  if (a->has_vs && std::abs(a->vs_fpm) > 300) {
    Color vc = a->vs_fpm < 0 ? C_VS_DOWN : C_GREEN;
    vs_arrow(it, x, y3 + 3, a->vs_fpm, vc);
    snprintf(b, sizeof(b), "%d", std::abs(static_cast<int>(a->vs_fpm)));
    it.print(x + 8, y3, f_medium_, vc, TextAlign::TOP_LEFT, b);
  }
  if (a->gs_kt >= 0) {
    snprintf(b, sizeof(b), "%.0f kt", a->gs_kt);
    it.print(128, y3, f_medium_, C_TEXT, TextAlign::TOP_RIGHT, b);
  }
  snprintf(b, sizeof(b), "%s km · %03.0f°", fmt_km(a->dist_km).c_str(), a->bearing);
  it.print(W - 5, y3, f_medium_, C_TEXT, TextAlign::TOP_RIGHT, b);
}

// ------------------------------------------------------------------ list

void SkyRadar::draw_list_(Display &it) {
  const auto &vis = traffic_.visible();
  const int y_head = STATUS_H + (banner_visible_() ? BANNER_H + 1 : 3);
  it.print(12, y_head, f_small_, C_FAINT, TextAlign::TOP_LEFT, "LOT");
  it.print(74, y_head, f_small_, C_FAINT, TextAlign::TOP_LEFT, "TRASA / TYP");
  it.print(160, y_head, f_small_, C_FAINT, TextAlign::TOP_RIGHT, "WYS.");
  it.print(196, y_head, f_small_, C_FAINT, TextAlign::TOP_RIGHT, "KM");
  it.print(236, y_head, f_small_, C_FAINT, TextAlign::TOP_RIGHT, "FAZA");
  if (list_scroll_ > std::max(0, static_cast<int>(vis.size()) - LIST_ROWS)) list_scroll_ = 0;
  for (int row = 0; row < LIST_ROWS; row++) {
    const int i = list_scroll_ + row;
    if (i >= static_cast<int>(vis.size())) break;
    const Aircraft &a = vis[i];
    const int y = LIST_Y0 + row * LIST_ROW_H;
    if (y < y_head + 12) continue;  // hidden under the banner
    const bool sel = strcmp(a.id, selected_id_) == 0;
    if (sel) it.filled_rectangle(0, y, W, LIST_ROW_H - 1, Color(11, 42, 51));
    it.horizontal_line(0, y + LIST_ROW_H - 1, W, C_ROW_LINE);
    const Color c = kind_color(a);
    it.filled_rectangle(0, y, 4, LIST_ROW_H - 1, c);
    print_fit(it, 10, y + LIST_ROW_H / 2, f_medium_, c, TextAlign::CENTER_LEFT, a.label(), 62);
    const RouteInfo *r = a.callsign[0] ? routes_.find(a.callsign) : nullptr;
    char b[32];
    if (r != nullptr && r->known)
      snprintf(b, sizeof(b), "%s-%s", r->from_iata, r->to_iata);
    else
      snprintf(b, sizeof(b), "%s", a.type[0] ? a.type : kind_name(a.kind));
    print_fit(it, 74, y + LIST_ROW_H / 2, f_small_, r && r->known ? C_TEXT : C_DIM, TextAlign::CENTER_LEFT, b, 54);
    std::string alt = fmt_alt(a.alt_ft, a.on_ground);
    it.print(152, y + LIST_ROW_H / 2, f_medium_, C_TEXT, TextAlign::CENTER_RIGHT, alt.c_str());
    if (a.has_vs) vs_arrow(it, 153, y + LIST_ROW_H / 2 - 4, a.vs_fpm, a.vs_fpm < 0 ? C_VS_DOWN : C_GREEN);
    it.print(196, y + LIST_ROW_H / 2, f_medium_, C_TEXT, TextAlign::CENTER_RIGHT, fmt_km(a.dist_km).c_str());
    const char *ph = a.phase == Phase::APPROACH  ? "PODEJ."
                     : a.phase == Phase::FINAL   ? "LĄD."
                     : a.phase == Phase::DEPARTURE ? "START"
                     : a.phase == Phase::GROUND  ? "ZIEMIA"
                                                 : "";
    it.print(236, y + LIST_ROW_H / 2, f_small_, a.phase == Phase::DEPARTURE ? C_GREEN : C_BLUE_TXT,
             TextAlign::CENTER_RIGHT, ph);
  }
  if (vis.empty()) it.print(W / 2, 140, f_medium_, C_DIM, TextAlign::CENTER, "Brak lotów w zasięgu");
  // Summary.
  const int ys = LIST_Y0 + LIST_ROWS * LIST_ROW_H + 4;
  it.horizontal_line(0, ys - 3, W, C_BORDER);
  char b[64];
  snprintf(b, sizeof(b), "Rejs. %d   GA/heli %d   Szyb./para %d   MIL %d", traffic_.count(Kind::AIRLINE),
           traffic_.count(Kind::GA) + traffic_.count(Kind::HELI),
           traffic_.count(Kind::GLIDER) + traffic_.count(Kind::PARA), traffic_.count(Kind::MILITARY));
  print_fit(it, 6, ys, f_small_, C_DIM, TextAlign::TOP_LEFT, b, W - 12);
  if (static_cast<int>(vis.size()) > LIST_ROWS) {
    snprintf(b, sizeof(b), "%d-%d z %d", list_scroll_ + 1,
             std::min(list_scroll_ + LIST_ROWS, static_cast<int>(vis.size())), static_cast<int>(vis.size()));
    it.print(W - 6, ys + 14, f_small_, C_FAINT, TextAlign::TOP_RIGHT, b);
  }
  draw_footer_(it, "stuknij lot: szczegóły · w górę/dół: przewiń");
}

// ------------------------------------------------------------------ details

void SkyRadar::draw_details_(Display &it) {
  const Aircraft *a = selected_locked_();
  const int top = STATUS_H + (banner_visible_() ? BANNER_H + 2 : 4);
  if (a == nullptr) {
    it.print(W / 2, 140, f_medium_, C_DIM, TextAlign::CENTER, "Brak wybranego lotu");
    draw_footer_(it, "stuknij: następny lot");
    return;
  }
  const Color c = kind_color(*a);
  it.print(8, top, f_xlarge_, c, TextAlign::TOP_LEFT, a->label());
  const RouteInfo *r = a->callsign[0] ? routes_.find(a->callsign) : nullptr;
  char b[64];
  snprintf(b, sizeof(b), "%s · %s", r && r->known && r->airline[0] ? r->airline : kind_name(a->kind),
           a->source == Source::OGN ? "OGN" : "ADS-B");
  print_fit(it, 8, top + 26, f_small_, C_DIM, TextAlign::TOP_LEFT, b, 150);
  if (a->phase != Phase::NONE) {
    snprintf(b, sizeof(b), "%s%s%s", phase_name(a->phase), a->runway >= 0 ? " " : "",
             a->runway >= 0 ? airport_.runway_ends[a->runway].name.c_str() : "");
    it.filled_rectangle(160, top + 2, 75, 15, a->phase == Phase::DEPARTURE ? C_GREEN_BG : C_BLUE_BG);
    print_fit(it, 197, top + 9, f_small_, a->phase == Phase::DEPARTURE ? C_GREEN : C_BLUE_TXT, TextAlign::CENTER, b, 72);
  }
  // Route box with progress.
  int y = top + 42;
  it.filled_rectangle(8, y, 224, 50, C_PANEL);
  if (r != nullptr && r->known) {
    it.print(16, y + 5, f_large_, C_TEXT, TextAlign::TOP_LEFT, r->from_iata);
    it.print(224, y + 5, f_large_, C_TEXT, TextAlign::TOP_RIGHT, r->to_iata);
    print_fit(it, 16, y + 27, f_small_, C_DIM, TextAlign::TOP_LEFT, r->from_city, 90);
    print_fit(it, 224, y + 27, f_small_, C_DIM, TextAlign::TOP_RIGHT, r->to_city, 90);
    const double d_from = distance_km(r->from_lat, r->from_lon, a->lat, a->lon);
    const double d_to = distance_km(a->lat, a->lon, r->to_lat, r->to_lon);
    const double prog = d_from + d_to > 1 ? d_from / (d_from + d_to) : 0;
    const int x0 = 66, x1 = 174, py = y + 14;
    it.horizontal_line(x0, py, x1 - x0, C_BORDER);
    const int px = x0 + static_cast<int>((x1 - x0) * prog);
    it.horizontal_line(x0, py, px - x0, c);
    it.filled_circle(px, py, 3, c);
    snprintf(b, sizeof(b), "%d%% · zostało %.0f km", static_cast<int>(prog * 100), d_to);
    it.print(W / 2, y + 41, f_small_, C_DIM, TextAlign::CENTER, b);
    if (a->gs_kt > 50 && d_to < 400) {
      snprintf(b, sizeof(b), "ETA ~%d min", static_cast<int>(d_to / (a->gs_kt * NM_KM) * 60 + 0.5));
      it.print(235, top + 26, f_small_, C_DIM, TextAlign::TOP_RIGHT, b);
    }
  } else {
    it.print(W / 2, y + 25, f_small_, C_DIM, TextAlign::CENTER,
             a->kind == Kind::AIRLINE ? "trasa: szukam..." : "lot bez planu (GA / szybowiec)");
  }
  // Grid of values.
  y += 58;
  const char *labels[9] = {"WYSOKOŚĆ", "PIONOWO", "PRĘDKOŚĆ", "KURS", "ODLEGŁOŚĆ", "NAMIAR", "TYP", "REJESTRACJA", "SQUAWK"};
  char vals[9][20];
  std::string alt = fmt_alt(a->alt_ft, a->on_ground);
  snprintf(vals[0], 20, "%s%s", alt.c_str(), (!a->on_ground && a->alt_ft != ALT_UNKNOWN && a->alt_ft < 6500) ? " ft" : "");
  if (a->has_vs)
    snprintf(vals[1], 20, "%+d fpm", static_cast<int>(a->vs_fpm));
  else
    copy_str(vals[1], "?");
  if (a->gs_kt >= 0)
    snprintf(vals[2], 20, "%.0f kt", a->gs_kt);
  else
    copy_str(vals[2], "?");
  if (a->track >= 0)
    snprintf(vals[3], 20, "%03.0f°", a->track);
  else
    copy_str(vals[3], "?");
  snprintf(vals[4], 20, "%s km", fmt_km(a->dist_km).c_str());
  snprintf(vals[5], 20, "%03.0f° %s", a->bearing, compass8(a->bearing));
  copy_str(vals[6], a->type[0] ? a->type : "?");
  copy_str(vals[7], a->reg[0] ? a->reg : "?");
  if (a->has_squawk)
    snprintf(vals[8], 20, "%04u", a->squawk);
  else
    copy_str(vals[8], "?");
  for (int i = 0; i < 9; i++) {
    const int gx = 8 + (i % 3) * 77, gy = y + (i / 3) * 31;
    it.print(gx, gy, f_small_, C_FAINT, TextAlign::TOP_LEFT, labels[i]);
    Color vc = C_TEXT;
    if (i == 1 && a->has_vs && a->vs_fpm < -300) vc = C_VS_DOWN;
    if (i == 8 && a->emergency != Emergency::NONE) vc = C_RED;
    print_fit(it, gx, gy + 13, f_medium_, vc, TextAlign::TOP_LEFT, vals[i], 74);
  }
  // Altitude profile.
  y += 95;
  if (y + 40 < FOOTER_Y && a->alt_n >= 2) {
    it.print(8, y, f_small_, C_FAINT, TextAlign::TOP_LEFT, "PROFIL WYSOKOŚCI · 10 min");
    const int gy = y + 12, gh = FOOTER_Y - gy - 4, gx = 8, gw = 224;
    it.filled_rectangle(gx, gy, gw, gh, C_PANEL);
    int lo = a->alt_hist[0], hi = a->alt_hist[0];
    for (int i = 0; i < a->alt_n; i++) {
      lo = std::min<int>(lo, a->alt_hist[i]);
      hi = std::max<int>(hi, a->alt_hist[i]);
    }
    if (hi - lo < 50) {
      hi += 25;
      lo -= 25;
    }
    int px = -1, py = -1;
    for (int i = 0; i < a->alt_n; i++) {
      int x = gx + 2 + (gw - 4) * (ALT_HIST_LEN - a->alt_n + i) / (ALT_HIST_LEN - 1);
      int yy = gy + gh - 2 - (gh - 4) * (a->alt_hist[i] - lo) / (hi - lo);
      if (px >= 0) it.line(px, py, x, yy, c);
      px = x;
      py = yy;
    }
    if (px >= 0) it.filled_circle(px, py, 2, c);
  }
  draw_footer_(it, "stuknij lub w górę/dół: następny lot");
}

// ------------------------------------------------------------------ airport

void SkyRadar::draw_airport_(Display &it) {
  const int top = STATUS_H + (banner_visible_() ? BANNER_H + 2 : 4);
  print_fit(it, 8, top, f_large_, C_TEXT, TextAlign::TOP_LEFT, airport_.name.c_str(), 150);
  const bool closed = airport_state_.closed;
  it.filled_rectangle(164, top, 70, 18, closed ? C_RED_BG : C_GREEN_BG);
  it.print(199, top + 9, f_small_, closed ? C_TEXT : Color(134, 239, 172), TextAlign::CENTER,
           closed ? "ZAMKNIĘTE" : "OTWARTE");
  int y = top + 22;
  if (closed || airport_state_.next_start > 0) {
    it.filled_rectangle(8, y, 226, 15, closed ? C_RED_BG : C_ORANGE_BG);
    std::string t = closed ? airport_state_.reason + " do " + fmt_time_(airport_state_.until, true)
                           : "NOTAM: zamknięcie " + fmt_time_(airport_state_.next_start, true) + "–" +
                                 fmt_time_(airport_state_.next_end);
    print_fit(it, 13, y + 7, f_small_, closed ? C_TEXT : C_ORANGE_TXT, TextAlign::CENTER_LEFT,
              t.c_str(), 216);
    y += 19;
  }
  // Runway in use (from recent movements, else wind).
  float head = 0, cross = 0;
  int rw = runway_for_wind(airport_, metar_, &head, &cross);
  const int64_t now = epoch_now_();
  std::string rw_name = rw >= 0 ? airport_.runway_ends[rw].name : "";
  bool from_traffic = false;
  for (const Movement &m : movement_log_)
    if (m.runway[0] && m.type != MovementType::GO_AROUND && now > 0 && now - m.time < 1800) {
      rw_name = m.runway;
      from_traffic = true;
      break;
    }
  it.filled_rectangle(8, y, 108, 86, C_PANEL);
  it.print(14, y + 4, f_small_, C_FAINT, TextAlign::TOP_LEFT, "PAS W UŻYCIU");
  it.print(62, y + 34, f_xlarge_, C_TEXT, TextAlign::CENTER, rw_name.empty() ? "?" : rw_name.c_str());
  it.filled_rectangle(18, y + 56, 88, 6, C_BORDER);
  it.print(14, y + 68, f_small_, C_DIM, TextAlign::TOP_LEFT, from_traffic ? "wg ruchu" : "wg wiatru");

  // Wind rose.
  it.filled_rectangle(124, y, 110, 86, C_PANEL);
  it.print(130, y + 4, f_small_, C_FAINT, TextAlign::TOP_LEFT, "WIATR");
  const int wx = 150, wy = y + 50;
  it.circle(wx, wy, 20, C_BORDER);
  it.print(wx, wy - 21, f_small_, C_FAINT, TextAlign::BOTTOM_CENTER, "N");
  if (metar_.valid && metar_.wdir >= 0 && metar_.wspd > 0) {
    // Arrow pointing where the wind blows to.
    const double th = metar_.wdir * DEG2RAD;
    const int tx = wx - static_cast<int>(18 * std::sin(th)), ty = wy + static_cast<int>(18 * std::cos(th));
    const int fx = wx + static_cast<int>(18 * std::sin(th)), fy = wy - static_cast<int>(18 * std::cos(th));
    it.line(fx, fy, tx, ty, Color(56, 189, 248));
    it.filled_circle(tx, ty, 3, Color(56, 189, 248));
  }
  char b[48];
  if (metar_.valid) {
    if (metar_.wdir >= 0)
      snprintf(b, sizeof(b), "%03d°", metar_.wdir);
    else
      copy_str(b, "VRB");
    it.print(176, y + 30, f_medium_, C_TEXT, TextAlign::TOP_LEFT, b);
    snprintf(b, sizeof(b), metar_.wgst ? "%d G%d kt" : "%d kt", metar_.wspd, metar_.wgst);
    it.print(176, y + 46, f_small_, C_TEXT, TextAlign::TOP_LEFT, b);
    if (rw >= 0) {
      snprintf(b, sizeof(b), "boczny %.0f kt", std::fabs(cross));
      it.print(176, y + 60, f_small_, C_DIM, TextAlign::TOP_LEFT, b);
    }
  } else {
    it.print(176, y + 40, f_small_, C_DIM, TextAlign::TOP_LEFT, "brak");
  }

  // METAR.
  y += 92;
  it.filled_rectangle(8, y, 226, 60, C_PANEL);
  if (metar_.valid) {
    std::string hm = fmt_time_(metar_.obs_time);
    snprintf(b, sizeof(b), "METAR · %s", hm.c_str());
    it.print(14, y + 4, f_small_, C_FAINT, TextAlign::TOP_LEFT, b);
    Color cat_bg = strcmp(metar_.cat, "VFR") == 0    ? C_GREEN_BG
                   : strcmp(metar_.cat, "MVFR") == 0 ? Color(30, 58, 138)
                   : strcmp(metar_.cat, "IFR") == 0  ? C_RED_BG
                                                     : Color(112, 26, 117);
    it.filled_rectangle(188, y + 3, 42, 13, cat_bg);
    it.print(209, y + 9, f_small_, C_TEXT, TextAlign::CENTER, metar_.cat);
    if (metar_.vis_m >= 9999)
      copy_str(b, "Widz. 10+ km");
    else if (metar_.vis_m >= 0)
      snprintf(b, sizeof(b), "Widz. %d m", metar_.vis_m);
    else
      copy_str(b, "Widz. ?");
    it.print(14, y + 18, f_small_, C_TEXT, TextAlign::TOP_LEFT, b);
    print_fit(it, 90, y + 18, f_small_, C_TEXT, TextAlign::TOP_LEFT, metar_.clouds[0] ? metar_.clouds : "-", 140);
    snprintf(b, sizeof(b), "%d° / %d°   QNH %d", metar_.temp, metar_.dew, metar_.qnh);
    it.print(14, y + 31, f_small_, C_TEXT, TextAlign::TOP_LEFT, b);
    if (metar_.ts || metar_.cb)
      it.print(232, y + 31, f_small_, Color(251, 191, 36), TextAlign::TOP_RIGHT, metar_.ts ? "burza" : "CB");
    else if (metar_.wx[0])
      it.print(232, y + 31, f_small_, Color(251, 191, 36), TextAlign::TOP_RIGHT, metar_.wx);
    print_fit(it, 14, y + 45, f_small_, C_FAINT, TextAlign::TOP_LEFT, metar_.raw + (strncmp(metar_.raw, "METAR ", 6) == 0 ? 6 : 0), 214);
  } else {
    it.print(W / 2, y + 30, f_small_, C_DIM, TextAlign::CENTER, "METAR: brak danych");
  }

  // Movements.
  y += 66;
  it.print(8, y, f_small_, C_FAINT, TextAlign::TOP_LEFT, "RUCH (z ADS-B)");
  snprintf(b, sizeof(b), "dziś: lądowania %d, starty %d", landings_today_, takeoffs_today_);
  it.print(234, y, f_small_, C_DIM, TextAlign::TOP_RIGHT, b);
  y += 13;
  int shown = 0;
  for (const Movement &m : movement_log_) {
    if (y + 13 > FOOTER_Y - 14 || shown >= 3) break;
    const char *sym = m.type == MovementType::LANDING ? "L" : m.type == MovementType::TAKEOFF ? "S" : "OD";
    Color mc = m.type == MovementType::TAKEOFF ? C_GREEN : m.type == MovementType::LANDING ? C_BLUE_TXT : C_ORANGE_TXT;
    it.print(8, y, f_small_, mc, TextAlign::TOP_LEFT, sym);
    it.print(24, y, f_small_, C_TEXT, TextAlign::TOP_LEFT, fmt_time_(m.time).c_str());
    it.print(56, y, f_small_, C_TEXT, TextAlign::TOP_LEFT, m.callsign);
    snprintf(b, sizeof(b), "%s %s%s%s", movement_name(m.type), m.runway, m.other_end[0] ? " · " : "", m.other_end);
    print_fit(it, 116, y, f_small_, C_DIM, TextAlign::TOP_LEFT, b, 118);
    y += 13;
    shown++;
  }
  if (shown == 0) it.print(8, y, f_small_, C_FAINT, TextAlign::TOP_LEFT, "brak wykrytych startów i lądowań");
  // Radio frequencies (MHz, AM), as configured.
  if (!frequencies_.empty()) {
    std::string fr;
    for (const auto &f : frequencies_) fr += (fr.empty() ? "" : "  ") + f.first + " " + f.second;
    print_fit(it, 8, FOOTER_Y - 14, f_small_, Color(165, 180, 252), TextAlign::TOP_LEFT, fr.c_str(), W - 16);
  }
  draw_footer_(it, "stuknij: odśwież METAR/NOTAM");
}

// ------------------------------------------------------------------ alerts

void SkyRadar::draw_alerts_(Display &it) {
  const auto &items = alerts_.items();
  if (alert_scroll_ > std::max(0, static_cast<int>(items.size()) - ALERT_VISIBLE)) alert_scroll_ = 0;
  if (items.empty()) {
    it.print(W / 2, 120, f_medium_, C_GREEN, TextAlign::CENTER, "Brak alertów");
    it.print(W / 2, 140, f_small_, C_DIM, TextAlign::CENTER, "NOTAM, squawk 7500/7600/7700,");
    it.print(W / 2, 153, f_small_, C_DIM, TextAlign::CENTER, "wojsko i awarie źródeł danych");
  }
  const int64_t now = epoch_now_();
  for (int k = 0; k < ALERT_VISIBLE; k++) {
    const int i = alert_scroll_ + k;
    if (i >= static_cast<int>(items.size())) break;
    const Alert &a = items[i];
    const int y = ALERT_Y0 + k * (ALERT_CARD_H + ALERT_GAP);
    if (y + ALERT_CARD_H > FOOTER_Y) break;
    Color edge, bg, head;
    const char *lvl;
    if (a.severity == Severity::CRITICAL) {
      edge = C_RED;
      bg = Color(42, 15, 18);
      head = Color(252, 165, 165);
      lvl = "KRYTYCZNY";
    } else if (a.severity == Severity::WARNING) {
      edge = C_ORANGE;
      bg = Color(43, 23, 5);
      head = C_ORANGE_TXT;
      lvl = "UWAGA";
    } else {
      edge = C_BORDER;
      bg = C_PANEL;
      head = C_DIM;
      lvl = "INFO";
    }
    it.filled_rectangle(4, y, 232, ALERT_CARD_H, bg);
    it.rectangle(4, y, 232, ALERT_CARD_H, edge);
    char b[48];
    snprintf(b, sizeof(b), "%s · %s%s", lvl, a.source.c_str(), a.acked ? "" : " · nowy");
    it.print(10, y + 3, f_small_, head, TextAlign::TOP_LEFT, b);
    if (a.start > 0 && now > 0) {
      std::string when = a.start > now ? "od " + fmt_time_(a.start, true) : "do " + fmt_time_(a.end, true);
      it.print(230, y + 3, f_small_, head, TextAlign::TOP_RIGHT, when.c_str());
    } else if (a.created > 0) {
      it.print(230, y + 3, f_small_, head, TextAlign::TOP_RIGHT, fmt_time_(a.created).c_str());
    }
    print_fit(it, 10, y + 16, f_medium_, C_TEXT, TextAlign::TOP_LEFT, a.title.c_str(), 220);
    print_wrapped(it, 10, y + 33, f_small_, C_DIM, a.text, 220, 12, 1);
  }
  char hint[64];
  if (static_cast<int>(items.size()) > ALERT_VISIBLE)
    snprintf(hint, sizeof(hint), "stuknij: potwierdź · w górę/dół (%d)", static_cast<int>(items.size()));
  else
    copy_str(hint, "stuknij: potwierdź i wycisz");
  draw_footer_(it, hint);
}

}  // namespace sky_radar
}  // namespace esphome
