#pragma once
// Screen geometry shared by the drawing code and the touch hit-testing (240x320 portrait).

#include <vector>

#include "types.h"

namespace esphome {
namespace sky_radar {
namespace layout {

static const int W = 240, H = 320;
static const int STATUS_H = 18;                 // status bar 0..17
static const int BANNER_Y = 18, BANNER_H = 16;  // alert banner 18..33 (when shown)
static const int RADAR_CX = 120, RADAR_CY = 152, RADAR_R = 104;
static const int PANEL_Y = 262;                 // selected-aircraft panel 262..319
static const int LIST_Y0 = 36, LIST_ROW_H = 22, LIST_ROWS = 9;
static const int ALERT_Y0 = 22, ALERT_CARD_H = 50, ALERT_GAP = 5, ALERT_VISIBLE = 5;
static const int FOOTER_Y = 300;                // hint line 300..319 on non-radar screens

// Status bar touch zones.
static const int STATUS_RANGE_X0 = 70, STATUS_RANGE_X1 = 170;  // centre: range / title
static const int STATUS_ALERT_X0 = 196;                        // right: alert icon

}  // namespace layout

/// Project a position onto the radar. Returns false when it lies outside the radar circle.
bool radar_project(double home_lat, double home_lon, float range_km, double lat, double lon, int &x, int &y);

/// Index of the aircraft whose radar symbol is closest to (tx, ty) within max_px, or -1.
int radar_hit(const std::vector<Aircraft> &list, double home_lat, double home_lon, float range_km, int tx, int ty,
              int max_px = 24);

/// Index into the list for a tap at y on the list screen, or -1.
int list_row_hit(int y, int scroll, int count);

/// Index of the alert card at y on the alert screen, or -1.
int alert_card_hit(int y, int scroll, int count);

}  // namespace sky_radar
}  // namespace esphome
