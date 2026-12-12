#include "airport_info.h"
#include "geo.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace esphome {
namespace sky_radar {

void airport_info_build_filter(JsonDocument &filter) {
  filter.clear();
  for (const char *f : {"icaoId", "iataId", "name", "lat", "lon", "elev", "freqs"}) filter[f] = true;
  JsonObject rw = filter["runways"].add<JsonObject>();
  rw["id"] = true;
  rw["dimension"] = true;
  rw["alignment"] = true;
}

/// "KRAKOW/J PAUL II INTERNATIONAL" -> "Krakow/J Paul Ii International" (shorter, easier to read).
static std::string title_case(const char *s) {
  std::string out;
  bool start = true;
  for (const char *p = s; *p; p++) {
    char c = *p;
    out += start ? static_cast<char>(toupper(static_cast<unsigned char>(c)))
                 : static_cast<char>(tolower(static_cast<unsigned char>(c)));
    start = !isalpha(static_cast<unsigned char>(c));
  }
  return out;
}

bool parse_airport_info(JsonObject o, Airport &ap, FrequencyList &freqs, float magdec) {
  const char *icao = o["icaoId"] | "";
  if (strlen(icao) != 4 || !o["lat"].is<float>() || !o["lon"].is<float>()) return false;
  Airport a;
  a.icao = icao;
  a.iata = o["iataId"] | "";
  a.name = title_case(o["name"] | icao);
  // Keep the part before '/' when the name is long ("Krakow/J Paul Ii International" -> "Krakow").
  size_t slash = a.name.find('/');
  if (a.name.size() > 18 && slash != std::string::npos && slash > 2) a.name = a.name.substr(0, slash);
  a.elevation_ft = static_cast<int32_t>((o["elev"] | 0.0f) * 3.28084f + 0.5f);
  const double lat = o["lat"].as<double>(), lon = o["lon"].as<double>();

  JsonArray runways = o["runways"].as<JsonArray>();
  for (JsonObject rw : runways) {
    const char *id = rw["id"] | "";
    const char *slash_id = strchr(id, '/');
    if (slash_id == nullptr || !rw["alignment"].is<float>()) continue;
    if (!isdigit(static_cast<unsigned char>(id[0]))) continue;  // helipads "H1/H1"
    const double hdg_true = norm360(rw["alignment"].as<float>() + magdec);  // landing direction of the first end
    double len_m = 2000;
    const char *dim = rw["dimension"] | "";
    if (isdigit(static_cast<unsigned char>(dim[0]))) len_m = atof(dim) * 0.3048;  // feet
    // First end ("07") is where aircraft land heading `hdg_true`: its threshold lies behind the centre.
    RunwayEnd a_end, b_end;
    a_end.name = std::string(id, slash_id - id);
    b_end.name = slash_id + 1;
    destination(lat, lon, norm360(hdg_true + 180), len_m / 2000.0, a_end.lat, a_end.lon);
    destination(lat, lon, hdg_true, len_m / 2000.0, b_end.lat, b_end.lon);
    a.runway_ends.push_back(a_end);
    a.runway_ends.push_back(b_end);
    if (a.runway_ends.size() >= 8) break;
  }
  a.finalize();
  if (a.runway_ends.empty()) {
    a.lat = lat;
    a.lon = lon;
  }

  // "ATIS,124.95;TWR,126.8"
  freqs.clear();
  std::string fs = o["freqs"] | "";
  size_t pos = 0;
  while (pos < fs.size() && freqs.size() < 6) {
    size_t end = fs.find(';', pos);
    std::string item = fs.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
    size_t comma = item.find(',');
    if (comma != std::string::npos && comma + 1 < item.size()) {
      char mhz[12];
      snprintf(mhz, sizeof(mhz), "%.3f", atof(item.c_str() + comma + 1));
      freqs.emplace_back(item.substr(0, comma), mhz);
    }
    if (end == std::string::npos) break;
    pos = end + 1;
  }
  freqs.emplace_back("AWARYJNA", "121.500");
  ap = a;
  return true;
}

}  // namespace sky_radar
}  // namespace esphome
