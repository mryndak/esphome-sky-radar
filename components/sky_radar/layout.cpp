#include "layout.h"
#include "geo.h"

#include <cmath>

namespace esphome {
namespace sky_radar {

bool radar_project(double home_lat, double home_lon, float range_km, double lat, double lon, int &x, int &y) {
  double east, north;
  offset_km(home_lat, home_lon, lat, lon, east, north);
  const double scale = layout::RADAR_R / static_cast<double>(range_km);
  x = layout::RADAR_CX + static_cast<int>(std::lround(east * scale));
  y = layout::RADAR_CY - static_cast<int>(std::lround(north * scale));
  return std::hypot(east, north) <= range_km;
}

int radar_hit(const std::vector<Aircraft> &list, double home_lat, double home_lon, float range_km, int tx, int ty,
              int max_px) {
  int best = -1;
  long best_d2 = static_cast<long>(max_px) * max_px;
  for (size_t i = 0; i < list.size(); i++) {
    int x, y;
    if (!radar_project(home_lat, home_lon, range_km, list[i].lat, list[i].lon, x, y)) continue;
    long d2 = static_cast<long>(x - tx) * (x - tx) + static_cast<long>(y - ty) * (y - ty);
    if (d2 <= best_d2) {
      best_d2 = d2;
      best = static_cast<int>(i);
    }
  }
  return best;
}

int list_row_hit(int y, int scroll, int count) {
  if (y < layout::LIST_Y0) return -1;
  int row = (y - layout::LIST_Y0) / layout::LIST_ROW_H;
  if (row >= layout::LIST_ROWS) return -1;
  int idx = scroll + row;
  return idx < count ? idx : -1;
}

int alert_card_hit(int y, int scroll, int count) {
  if (y < layout::ALERT_Y0) return -1;
  int step = layout::ALERT_CARD_H + layout::ALERT_GAP;
  int k = (y - layout::ALERT_Y0) / step;
  if ((y - layout::ALERT_Y0) % step >= layout::ALERT_CARD_H || k >= layout::ALERT_VISIBLE) return -1;
  int idx = scroll + k;
  return idx < count ? idx : -1;
}

}  // namespace sky_radar
}  // namespace esphome
