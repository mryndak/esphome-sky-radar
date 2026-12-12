// Host unit tests for the parsing and traffic logic of the sky_radar component.
// Build & run: make -C tests

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "adsb.h"
#include "airport_info.h"
#include "airspace.h"
#include "airspace_sample.h"
#include "alerts.h"
#include "classify.h"
#include "geo.h"
#include "gesture.h"
#include "layout.h"
#include "json_stream.h"
#include "metar.h"
#include "notam.h"
#include "ogn.h"
#include "routes.h"
#include "traffic.h"

using namespace esphome::sky_radar;

static int g_failed = 0, g_checks = 0;
#define CHECK(cond)                                                    \
  do {                                                                 \
    g_checks++;                                                        \
    if (!(cond)) {                                                     \
      g_failed++;                                                      \
      printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
    }                                                                  \
  } while (0)
#define CHECK_NEAR(a, b, tol) CHECK(std::fabs((a) - (b)) <= (tol))
#define CHECK_STR(a, b) CHECK(std::string(a) == std::string(b))
#define TEST(name) static void name()
#define RUN(name)              \
  do {                         \
    printf("%s\n", #name);     \
    name();                    \
  } while (0)

// Niechobrz and EPRZ (runway thresholds from the airport's infrastructure document).
static const double HOME_LAT = 49.9823, HOME_LON = 21.8690;

static Airport eprz() {
  Airport ap;
  ap.icao = "EPRZ";
  ap.iata = "RZE";
  ap.elevation_ft = 675;
  ap.runway_ends.push_back({"09", 50.110186, 22.001544, 0});
  ap.runway_ends.push_back({"27", 50.109594, 22.046272, 0});
  ap.finalize();
  return ap;
}

// ---------------------------------------------------------------- geo

TEST(test_geo) {
  Airport ap = eprz();
  double d = distance_km(HOME_LAT, HOME_LON, ap.lat, ap.lon);
  CHECK(d > 17 && d < 20);
  double b = bearing_deg(HOME_LAT, HOME_LON, ap.lat, ap.lon);
  CHECK(b > 30 && b < 45);
  CHECK_NEAR(ap.runway_ends[0].heading, 91.0, 1.0);
  CHECK_NEAR(ap.runway_ends[1].heading, 271.0, 1.0);
  CHECK_NEAR(angle_diff(10, 350), 20, 1e-9);
  CHECK_NEAR(angle_diff(350, 10), -20, 1e-9);
  double lat2, lon2;
  destination(HOME_LAT, HOME_LON, 45, 10, lat2, lon2);
  CHECK_NEAR(distance_km(HOME_LAT, HOME_LON, lat2, lon2), 10, 0.01);
  CHECK_NEAR(bearing_deg(HOME_LAT, HOME_LON, lat2, lon2), 45, 0.1);
  double e, n;
  offset_km(HOME_LAT, HOME_LON, lat2, lon2, e, n);
  CHECK_NEAR(e, 7.07, 0.05);
  CHECK_NEAR(n, 7.07, 0.05);
  CHECK_STR(compass8(52), "NE");
  CHECK_STR(compass8(359), "N");
}

// ---------------------------------------------------------------- classify

TEST(test_classify) {
  CHECK(is_airline_callsign("LOT3AB"));
  CHECK(is_airline_callsign("RYR5TP"));
  CHECK(!is_airline_callsign("SPKTA"));
  CHECK(!is_airline_callsign("RCH871"));  // military
  CHECK(is_military_callsign("RCH871"));
  CHECK(is_military_callsign("NATO01"));
  CHECK(!is_military_callsign("SAMOLOT"));
  CHECK(is_military_hex("AE1234"));
  CHECK(!is_military_hex("48AE01"));
  CHECK(is_helicopter_type("EC35"));
  CHECK(is_helicopter_type("A139"));
  CHECK(is_helicopter_type("W3"));
  CHECK(!is_helicopter_type("A20N"));
  CHECK(!is_helicopter_type("A124"));
  CHECK(!is_helicopter_type("B738"));
  CHECK(!is_helicopter_type("E75L"));
  CHECK(is_air_defence_type("F16"));
  CHECK(is_air_defence_type("K35R"));
  CHECK(!is_air_defence_type("C17"));

  CHECK(classify_adsb("LOT3AB", "A3", 0, "E75L", "48AE01", "SP-LIM") == Kind::AIRLINE);
  CHECK(classify_adsb("SPKTA", "A1", 0, "C172", "48C0A1", "SP-KTA") == Kind::GA);
  CHECK(classify_adsb("RCH871", "A5", 0, "C17", "AE07E1", "") == Kind::MILITARY);
  CHECK(classify_adsb("PLF105", "A3", 1, "B737", "48D801", "") == Kind::MILITARY);
  CHECK(classify_adsb("SPHXA", "A7", 0, "EC35", "48C111", "SP-HXA") == Kind::HELI);
  CHECK(classify_adsb("", "B1", 0, "", "48C222", "") == Kind::GLIDER);
  CHECK(classify_adsb("", "C1", 0, "", "48C333", "") == Kind::GROUND);

  CHECK(classify_ogn(1) == Kind::GLIDER);
  CHECK(classify_ogn(7) == Kind::PARA);
  CHECK(classify_ogn(3) == Kind::HELI);
  CHECK(emergency_from_squawk(7700) == Emergency::GENERAL);
  CHECK(emergency_from_squawk(7600) == Emergency::RADIO);
  CHECK(emergency_from_squawk(7500) == Emergency::HIJACK);
  CHECK(emergency_from_squawk(2341) == Emergency::NONE);
  CHECK(emergency_from_string("none") == Emergency::NONE);
  CHECK(emergency_from_string("minfuel") == Emergency::OTHER);
}

// ---------------------------------------------------------------- ADS-B

// Real answer of https://api.adsb.lol/v2/point/50.11/22.02/40 (12 Dec 2026), plus synthetic entries.
static const char *ADSB_SAMPLE = R"({"ac":[
{"hex":"a97639","type":"adsb_icao","flight":"CKS9786 ","r":"N709CK","t":"B744","alt_baro":18275,"alt_geom":17350,"gs":454.1,"ias":327,"tas":412,"mach":0.684,"wd":336,"ws":44,"oat":-34,"tat":-12,"track":175.96,"track_rate":0.00,"roll":0.00,"mag_heading":171.39,"true_heading":178.05,"baro_rate":2240,"geom_rate":2240,"squawk":"6032","emergency":"none","category":"A5","nav_qnh":1013.6,"nav_altitude_mcp":32992,"nav_altitude_fms":33008,"nav_heading":172.27,"lat":49.632339,"lon":21.701829,"nic":8,"rc":186,"seen_pos":0.000,"version":2,"nic_baro":1,"nac_p":10,"nac_v":2,"sil":3,"sil_type":"perhour","gva":2,"sda":2,"alert":0,"spi":0,"mlat":[],"tisb":[],"messages":9987,"seen":0.0,"rssi":-11.2,"dst":31.163,"dir":203.4},
{"hex":"48ae01","flight":"LOT3AB  ","r":"SP-LIM","t":"E75L","alt_baro":2900,"gs":160,"track":271,"baro_rate":-800,"squawk":"7700","emergency":"general","category":"A3","lat":50.1,"lon":22.2,"seen_pos":1.5},
{"hex":"48c0a1","flight":"SPKTA","t":"C172","alt_baro":"ground","gs":12,"track":90,"category":"A1","lat":50.11,"lon":22.0,"seen_pos":2},
{"hex":"48c0a2","flight":"OLD1","alt_baro":3000,"lat":50.0,"lon":22.0,"seen_pos":120},
{"hex":"48c0a3","flight":"NOPOS","alt_baro":3000},
{"hex":"ae07e1","flight":"RCH871","t":"C17","alt_baro":12000,"lat":50.05,"lon":22.1,"seen_pos":0,"dbFlags":1}
]
,"msg": "No error","now": 1797081234501,"total": 6})";

TEST(test_adsb) {
  JsonDocument filter, doc;
  adsb_build_filter(filter);
  StringReader r(ADSB_SAMPLE);
  std::vector<Aircraft> out;
  int n = for_each_array_element(r, doc, filter, [&](JsonObject o) {
    Aircraft a;
    if (adsb_from_json(o, a, 100000)) out.push_back(a);
  }, 100);
  CHECK(n == 6);
  CHECK(out.size() == 4);  // OLD1 (stale) and NOPOS dropped
  const Aircraft &c = out[0];
  CHECK_STR(c.id, "A97639");
  CHECK_STR(c.callsign, "CKS9786");
  CHECK_STR(c.reg, "N709CK");
  CHECK_STR(c.type, "B744");
  CHECK(c.alt_ft == 18275);
  CHECK_NEAR(c.track, 175.96, 0.01);
  CHECK(c.vs_fpm == 2240);
  CHECK(c.squawk == 6032);
  CHECK(c.kind == Kind::AIRLINE);
  CHECK(c.emergency == Emergency::NONE);
  CHECK(c.seen_ms == 100000);

  const Aircraft &l = out[1];
  CHECK_STR(l.callsign, "LOT3AB");
  CHECK(l.emergency == Emergency::GENERAL);
  CHECK(l.seen_ms == 98500);

  const Aircraft &g = out[2];
  CHECK(g.on_ground);
  CHECK(g.alt_ft == ALT_UNKNOWN);
  CHECK(g.kind == Kind::GA);

  CHECK(out[3].kind == Kind::MILITARY);
  CHECK(out[3].military);

  // Empty array and garbage.
  StringReader r2(R"({"ac":[],"msg":"No error"})");
  CHECK(for_each_array_element(r2, doc, filter, [&](JsonObject) {}, 10) == 0);
  StringReader r3("Too many requests");
  CHECK(for_each_array_element(r3, doc, filter, [&](JsonObject) {}, 10) == -1);
}

// ---------------------------------------------------------------- OGN

TEST(test_ogn) {
  Aircraft a;
  // Glider, FLARM address (lines captured from aprs.glidernet.org).
  OgnResult r = parse_ogn_line(
      "FLRDF0A20>OGFLR,qAS,LZNI2:/131532h4829.07N/01815.37E'224/050/A=003905 !W26! id06DF0A20 -336fpm +0.0rot 4.5dB "
      "-4.6kHz gps2x4",
      a, 5000);
  CHECK(r == OgnResult::OK);
  CHECK_STR(a.id, "FLRDF0A20");
  CHECK(a.kind == Kind::GLIDER);
  CHECK(a.source == Source::OGN);
  CHECK_NEAR(a.lat, 48 + 29.072 / 60, 1e-6);
  CHECK_NEAR(a.lon, 18 + 15.376 / 60, 1e-6);
  CHECK_NEAR(a.track, 224, 0.1);
  CHECK_NEAR(a.gs_kt, 50, 0.1);
  CHECK(a.alt_ft == 3905);
  CHECK(a.vs_fpm == -336);
  CHECK(a.seen_ms == 5000);

  // ICAO-addressed FLARM (helicopter): id is the hex so it merges with ADS-B.
  r = parse_ogn_line(
      "ICA49D51E>OGFLR7,qAS,LKPN:/131532h5011.61N/01600.33EX347/070/A=001582 !W64! id0D49D51E +178fpm +0.2rot",
      a, 1);
  CHECK(r == OgnResult::OK);
  CHECK_STR(a.id, "49D51E");
  CHECK(a.kind == Kind::HELI);

  CHECK(parse_ogn_line("ICA48AF10>OGADSB,qAS,AVX1286:/131534h5030.05N/02002.58E^027/358/A=012901 !W17! id2548AF10 "
                       "+2304fpm FL135.81 A3:LOT3920",
                       a, 1) == OgnResult::DUPLICATE_ADSB);
  CHECK(parse_ogn_line("# aprsc 3.0.2-gf.1-g206515b", a, 1) == OgnResult::COMMENT);
  CHECK(parse_ogn_line("LKOL>OGNDVS,TCPIP*,qAC,GLIDERN2:>131532h 560:6 2.938s/0ms", a, 1) == OgnResult::NOT_POSITION);
  // Static object (type 0xF).
  CHECK(parse_ogn_line("OGN85E209>OGNTRK,qAS,EPPG:/______h5214.21N\\01614.68En000/000/A=000328 !W15! id3F85E209 "
                       "+000fpm",
                       a, 1) == OgnResult::NOT_POSITION);
  // No-track bit set: must be dropped.
  CHECK(parse_ogn_line("FLRDDA5BA>OGFLR,qAS,LFMX:/165829h4415.41N/00600.03E'342/049/A=005524 !W52! id45DDA5BA -454fpm",
                       a, 1) == OgnResult::NO_TRACK);
  // Paraglider via FANET.
  r = parse_ogn_line("FNT11C0D2>OGNFNT,qAS,Bialka:/101010h5000.00N/02150.00Eg180/012/A=003500 !W00! id1E11C0D2 +200fpm",
                     a, 1);
  CHECK(r == OgnResult::OK);
  CHECK(a.kind == Kind::PARA);

  char login[128];
  ogn_login_line(login, sizeof(login), 49.98, 21.87, 50, "1.0");
  CHECK(strstr(login, "filter r/49.9800/21.8700/50") != nullptr);
  CHECK(strstr(login, "pass -1") != nullptr);
}

// ---------------------------------------------------------------- METAR

TEST(test_metar) {
  Airport ap = eprz();
  // Real answer of aviationweather.gov for EPRZ (12 Dec 2026).
  const char *json =
      R"([{"icaoId":"EPRZ","receiptTime":"2026-12-12T13:02:10.795Z","obsTime":1797080400,"reportTime":"2026-12-12T13:00:00.000Z","temp":0,"dewp":-3,"wdir":260,"wspd":13,"visib":"6+","altim":1009,"qcField":0,"metarType":"METAR","rawOb":"METAR EPRZ 121300Z 26013KT 9999 BKN020CB M00/M03 Q1009","lat":50.112,"lon":22.025,"elev":206,"name":"Rzeszów/Jasionka Arpt, PP, PL","cover":"BKN","clouds":[{"cover":"BKN","base":2000}],"fltCat":"MVFR"}])";
  JsonDocument filter, doc;
  metar_build_filter(filter);
  CHECK(!deserializeJson(doc, json, DeserializationOption::Filter(filter)));
  Metar m;
  CHECK(parse_metar_json(doc, m));
  CHECK(m.obs_time == 1797080400);
  CHECK(m.wdir == 260);
  CHECK(m.wspd == 13);
  CHECK(m.vis_m == 9999);
  CHECK(m.cb);
  CHECK_STR(m.clouds, "BKN 2000 ft");
  CHECK(m.temp == 0);
  CHECK(m.dew == -3);
  CHECK(m.qnh == 1009);
  CHECK_STR(m.cat, "MVFR");
  float head = 0, cross = 0;
  int rw = runway_for_wind(ap, m, &head, &cross);
  CHECK(rw == 1);
  CHECK_STR(ap.runway_ends[rw].name.c_str(), "27");
  CHECK(head > 12);
  CHECK(std::fabs(cross) < 3);

  Metar f;
  f.valid = true;
  decode_metar_raw("METAR EPRZ 120600Z VRB02KT 0300 R27/0450N FG VV001 M02/M02 Q1021 NOSIG", f);
  CHECK(f.wdir == -1);
  CHECK(f.vis_m == 300);
  CHECK(f.fog);
  CHECK_STR(f.wx, "FG");
  CHECK_STR(f.clouds, "VV 100 ft");
  CHECK_STR(f.cat, "LIFR");
  CHECK(f.temp == -2);
  CHECK(runway_for_wind(ap, f) == -1);

  Metar s;
  decode_metar_raw("METAR EPRZ 121530Z 09015G28KT 4000 -SHSN BKN008 OVC015 M01/M02 Q0998 TEMPO 1500 SN", s);
  CHECK(s.wdir == 90);
  CHECK(s.wgst == 28);
  CHECK(s.snow);
  CHECK_STR(s.wx, "-SHSN");
  CHECK_STR(s.clouds, "BKN 800 ft");
  CHECK_STR(s.cat, "IFR");

  Metar c;
  decode_metar_raw("METAR EPRZ 121200Z 27005KT CAVOK 12/03 Q1025", c);
  CHECK(c.cavok);
  CHECK_STR(c.cat, "VFR");
  CHECK_STR(c.clouds, "CAVOK");
}

// ---------------------------------------------------------------- NOTAM

static const char *NOTAM_SAMPLE = R"([
{"id":"A1873/26","entity":"FA","status":"LC","Qcode":"FALC","Area":"AGA","message":"AD CLSD DUE TO UNPLANNED MIL ACT RELATED TO ENSURING STATE SECURITY.","startdate":"2026-12-12T14:00:00.000Z","enddate":"2026-12-12T16:00:00.000Z","all":"A1873/26 NOTAMN\nQ) EPWW/QFALC/IV/NBO/A/000/999/5007N02201E005\nA) EPRZ B) 2612121400 C) 2612121600\nE) AD CLSD DUE TO UNPLANNED MIL ACT RELATED TO ENSURING STATE SECURITY.","location":"EPRZ","isICAO":true,"key":"A1873/26-EPRZ","type":"airport","StateCode":"POL","StateName":"Poland","quality":{"score":90}},
{"id":"A1801/26","Qcode":"LIAS","message":"RWY 27 PAPI U/S","startdate":"2026-12-01T00:00:00.000Z","enddate":"PERM","all":"A1801/26 NOTAMN\nQ) EPWW/QLIAS/IV/NBO/A/000/999/5007N02201E005\nA) EPRZ B) 2612010000 C) PERM\nE) RWY 27 PAPI U/S","location":"EPRZ"},
{"id":"A1702/26","Qcode":"MXLC","message":"TWY C CLSD","startdate":"2026-12-01T00:00:00.000Z","enddate":"2026-12-31T23:59:00.000Z","all":"Q) EPWW/QMXLC/IV/M/A/000/999/5007N02201E005","location":"EPRZ"},
{"id":"B0999/26","Qcode":"RTCA","message":"EP R129 ACTIVATED","startdate":"2026-12-10T00:00:00.000Z","enddate":"2026-12-18T23:59:00.000Z","all":"Q) EPWW/QRTCA/IV/BO/W/000/095/5010N02215E030\nA) EPWW","location":"EPWW"},
{"id":"B0500/26","Qcode":"RTCA","message":"EP R50 GDANSK ACTIVATED","startdate":"2026-12-10T00:00:00.000Z","enddate":"2026-12-18T23:59:00.000Z","all":"Q) EPWW/QRTCA/IV/BO/W/000/095/5422N01840E010","location":"EPWW"},
{"id":"B0777/26","Qcode":"GAXX","message":"GNSS SIGNAL UNRELIABLE OR NOT AVAILABLE DUE TO INTERFERENCE","startdate":"2026-12-01T00:00:00.000Z","enddate":"2026-12-31T23:59:00.000Z","all":"Q) EPWW/QGAXX/IV/NBO/E/000/999/5200N02000E999","location":"EPWW"},
{"id":"B0001/26","Qcode":"OBCE","message":"CRANE ERECTED","startdate":"2026-12-01T00:00:00.000Z","enddate":"2026-12-31T23:59:00.000Z","all":"Q) EPWW/QOBCE/IV/M/AE/000/005/5300N02000E999","location":"EPWW"},
{"id":"A1000/26","Qcode":"MRLC","message":"RWY 09/27 CLSD","startdate":"2026-11-01T00:00:00.000Z","enddate":"2026-11-02T00:00:00.000Z","all":"","location":"EPRZ"}
])";

TEST(test_notam) {
  const int64_t now = make_epoch_utc(2026, 12, 12, 13, 32, 0);
  CHECK(parse_iso8601("2026-12-12T14:00:00.000Z") == make_epoch_utc(2026, 12, 12, 14, 0, 0));
  CHECK(parse_iso8601("2026-12-12T14:00:00Z") == 1797084000);
  CHECK(parse_iso8601("2612121400") == 1797084000);
  CHECK(parse_iso8601("") == 0);
  CHECK(make_epoch_utc(1970, 1, 1, 0, 0, 0) == 0);
  CHECK(make_epoch_utc(2000, 3, 1, 0, 0, 0) == 951868800);

  Notam q;
  CHECK(parse_q_line("A1873/26 NOTAMN\nQ) EPWW/QFALC/IV/NBO/A/000/999/5007N02201E005\nA) EPRZ", q));
  CHECK_STR(q.qcode, "FALC");
  CHECK(q.has_area);
  CHECK_NEAR(q.q_lat, 50 + 7 / 60.0, 1e-9);
  CHECK_NEAR(q.q_lon, 22 + 1 / 60.0, 1e-9);
  CHECK_NEAR(q.q_radius_nm, 5, 1e-9);

  JsonDocument filter, doc;
  notam_build_filter(filter);
  StringReader r(NOTAM_SAMPLE);
  std::vector<Notam> kept;
  int n = for_each_array_element(r, doc, filter, [&](JsonObject o) {
    Notam x;
    if (notam_from_json(o, x) && notam_relevant(x, "EPRZ", true, HOME_LAT, HOME_LON, 25, now)) notam_keep(kept, x, 16);
  }, 100);
  CHECK(n == 8);
  // Kept: A1873 (closure), A1801 (PAPI), A1702 (taxiway), B0999 (R129 near), B0777 (GNSS FIR-wide).
  // Dropped: B0500 (Gdańsk), B0001 (FIR-wide obstacle), A1000 (expired).
  CHECK(kept.size() == 5);
  auto find = [&](const char *id) -> const Notam * {
    for (const Notam &x : kept)
      if (strcmp(x.id, id) == 0) return &x;
    return nullptr;
  };
  const Notam *clsd = find("A1873/26");
  CHECK(clsd != nullptr);
  if (clsd) {
    CHECK(clsd->category == NotamCategory::AERODROME_CLOSED);
    CHECK(clsd->severity == Severity::CRITICAL);
    CHECK_STR(clsd->title, "Lotnisko zamknięte (wojsko)");
    CHECK(clsd->start == make_epoch_utc(2026, 12, 12, 14, 0, 0));
    CHECK(clsd->end == make_epoch_utc(2026, 12, 12, 16, 0, 0));
    CHECK(!notam_active(*clsd, now));
    CHECK(notam_active(*clsd, now + 3600));
  }
  const Notam *papi = find("A1801/26");
  CHECK(papi != nullptr && papi->category == NotamCategory::LIGHTING && papi->severity == Severity::INFO);
  CHECK(papi != nullptr && papi->end > now + 365LL * 86400);
  const Notam *twy = find("A1702/26");
  CHECK(twy != nullptr && twy->category != NotamCategory::RUNWAY_CLOSED);
  const Notam *r129 = find("B0999/26");
  CHECK(r129 != nullptr && r129->category == NotamCategory::RESTRICTED_AREA && r129->severity == Severity::WARNING);
  const Notam *gnss = find("B0777/26");
  CHECK(gnss != nullptr && gnss->category == NotamCategory::GNSS);
  CHECK(find("B0500/26") == nullptr);
  CHECK(find("B0001/26") == nullptr);
  CHECK(find("A1000/26") == nullptr);

  // Runway closure at a single-runway airport is a closure of the airport.
  Notam rw;
  copy_str(rw.qcode, "MRLC");
  copy_str(rw.location, "EPRZ");
  copy_str(rw.text, "RWY 09/27 CLSD");
  classify_notam(rw, "EPRZ", true);
  CHECK(rw.category == NotamCategory::RUNWAY_CLOSED && rw.severity == Severity::CRITICAL);
  classify_notam(rw, "EPRZ", false);
  CHECK(rw.severity == Severity::WARNING);

  // Airport state.
  Airport ap = eprz();
  AirportState st = airport_state(kept, ap, now, 24 * 3600);
  CHECK(!st.closed);
  CHECK(st.next_start == make_epoch_utc(2026, 12, 12, 14, 0, 0));
  st = airport_state(kept, ap, now + 3600, 24 * 3600);
  CHECK(st.closed);
  CHECK(st.until == make_epoch_utc(2026, 12, 12, 16, 0, 0));

  // Wrapped form {"notams":[...]}.
  StringReader r2(R"({"notams":[{"id":"X1/26","location":"EPRZ","Qcode":"FALC","message":"AD CLSD","startdate":"2026-12-12T00:00:00Z","enddate":"2026-12-13T00:00:00Z"}]})");
  std::vector<Notam> k2;
  for_each_array_element(r2, doc, filter, [&](JsonObject o) {
    Notam x;
    if (notam_from_json(o, x) && notam_relevant(x, "EPRZ", true, HOME_LAT, HOME_LON, 25, now)) notam_keep(k2, x, 4);
  }, 10);
  CHECK(k2.size() == 1);
  CHECK(airport_state(k2, ap, now, 3600).closed);

  // Full list: a more important NOTAM replaces the least important one.
  std::vector<Notam> small;
  Notam info, crit;
  info.severity = Severity::INFO;
  crit.severity = Severity::CRITICAL;
  notam_keep(small, info, 1);
  notam_keep(small, crit, 1);
  CHECK(small.size() == 1 && small[0].severity == Severity::CRITICAL);
}

// ---------------------------------------------------------------- routes

TEST(test_routes) {
  const char *json =
      R"({"response":{"flightroute":{"callsign":"LOT3AB","callsign_icao":"LOT3AB","callsign_iata":"LO3AB","airline":{"name":"LOT Polish Airlines","icao":"LOT","iata":"LO","country":"Poland","country_iso":"PL","callsign":"POLLOT"},"origin":{"country_iso_name":"PL","country_name":"Poland","elevation":308,"iata_code":"POZ","icao_code":"EPPO","latitude":52.421,"longitude":16.8263,"municipality":"Poznań","name":"Poznań-Ławica Airport"},"destination":{"country_iso_name":"PL","country_name":"Poland","elevation":362,"iata_code":"WAW","icao_code":"EPWA","latitude":52.1657,"longitude":20.9671,"municipality":"Warsaw","name":"Warsaw Chopin Airport"}}}})";
  JsonDocument filter, doc;
  route_build_filter(filter);
  CHECK(!deserializeJson(doc, json, DeserializationOption::Filter(filter)));
  RouteInfo r;
  parse_adsbdb_route(doc, "LOT3AB", r);
  CHECK(r.known);
  CHECK_STR(r.from_iata, "POZ");
  CHECK_STR(r.to_icao, "EPWA");
  CHECK_STR(r.from_city, "Poznań");
  CHECK_STR(r.airline, "LOT Polish Airlines");
  CHECK_NEAR(r.to_lat, 52.1657, 1e-6);

  CHECK(!deserializeJson(doc, R"({"response":"unknown callsign"})", DeserializationOption::Filter(filter)));
  RouteInfo u;
  parse_adsbdb_route(doc, "XXX123", u);
  CHECK(!u.known);
  CHECK_STR(u.callsign, "XXX123");

  RouteCache cache(2);
  cache.put(r);
  cache.put(u);
  CHECK(cache.find("LOT3AB") != nullptr);
  RouteInfo third;
  copy_str(third.callsign, "WZZ1RG");
  cache.put(third);  // evicts the least recently used (LOT3AB)
  CHECK(cache.find("LOT3AB") == nullptr);
  CHECK(cache.find("XXX123") != nullptr);
}

// ---------------------------------------------------------------- traffic, phases and movements

static Aircraft make_ac(const char *id, const char *cs, double lat, double lon, int alt, float track, int vs, float gs,
                        uint32_t seen) {
  Aircraft a;
  copy_str(a.id, id);
  copy_str(a.callsign, cs);
  a.kind = Kind::AIRLINE;
  a.lat = lat;
  a.lon = lon;
  a.alt_ft = alt;
  a.track = track;
  a.vs_fpm = static_cast<int16_t>(vs);
  a.has_vs = true;
  a.gs_kt = gs;
  a.seen_ms = seen;
  return a;
}

TEST(test_phase) {
  Airport ap = eprz();
  const RunwayEnd &t27 = ap.runway_ends[1];
  double lat, lon;
  // 8 km out on the extended centre line of RWY 27 (east of the threshold), heading 271, 2500 ft AGL.
  destination(t27.lat, t27.lon, norm360(t27.heading + 180), 8, lat, lon);
  Aircraft a = make_ac("48AE01", "LOT3AB", lat, lon, 675 + 2500, t27.heading, -700, 150, 0);
  CHECK(detect_phase(a, ap) == Phase::FINAL);
  CHECK(a.runway == 1);

  // Same place but 25 degrees off the centre line: approach, not final.
  destination(t27.lat, t27.lon, norm360(t27.heading + 180 + 25), 8, lat, lon);
  Aircraft b = make_ac("48AE02", "LOT3AC", lat, lon, 675 + 2500, bearing_deg(lat, lon, ap.lat, ap.lon), -700, 150, 0);
  CHECK(detect_phase(b, ap) == Phase::APPROACH);

  // Departure: 4 km west of the RWY 09 threshold after taking off from 27, climbing.
  const RunwayEnd &t09 = ap.runway_ends[0];
  destination(t09.lat, t09.lon, 271, 4, lat, lon);
  Aircraft c = make_ac("48AE03", "WZZ1RG", lat, lon, 675 + 1800, 271, 2000, 170, 0);
  CHECK(detect_phase(c, ap) == Phase::DEPARTURE);
  CHECK(c.runway == 1);

  // On the ground at the airport.
  Aircraft g = make_ac("48AE04", "LOT3AD", ap.lat, ap.lon, ALT_UNKNOWN, 90, 0, 10, 0);
  g.on_ground = true;
  CHECK(detect_phase(g, ap) == Phase::GROUND);

  // High overflight: nothing.
  Aircraft o = make_ac("48AE05", "RYR5TP", ap.lat, ap.lon, 35000, 118, 0, 450, 0);
  CHECK(detect_phase(o, ap) == Phase::NONE);

  // Gliders never get a phase.
  Aircraft gl = a;
  gl.kind = Kind::GLIDER;
  CHECK(detect_phase(gl, ap) == Phase::NONE);
}

TEST(test_movements) {
  Airport ap = eprz();
  const RunwayEnd &t27 = ap.runway_ends[1];
  Traffic tr;
  tr.set_home(HOME_LAT, HOME_LON);
  tr.set_range_km(50);
  tr.set_airport(&ap);
  std::vector<Movement> ev;
  RouteCache routes;
  RouteInfo ri;
  copy_str(ri.callsign, "LOT3AB");
  ri.known = true;
  copy_str(ri.from_iata, "WAW");
  copy_str(ri.to_iata, "RZE");
  routes.put(ri);

  // Landing seen down to the ground.
  double lat, lon;
  destination(t27.lat, t27.lon, norm360(t27.heading + 180), 6, lat, lon);
  uint32_t t = 1000;
  tr.merge_adsb({make_ac("48AE01", "LOT3AB", lat, lon, 675 + 1900, t27.heading, -700, 140, t)});
  tr.tick(t, 1797080000, ev, &routes);
  CHECK(ev.empty());
  CHECK(tr.visible().size() == 1 && tr.visible()[0].phase == Phase::FINAL);
  t += 60000;
  Aircraft on_rwy = make_ac("48AE01", "LOT3AB", t27.lat, t27.lon - 0.01, ALT_UNKNOWN, t27.heading, 0, 40, t);
  on_rwy.on_ground = true;
  tr.merge_adsb({on_rwy});
  tr.tick(t, 1797080060, ev, &routes);
  CHECK(ev.size() == 1);
  if (!ev.empty()) {
    CHECK(ev[0].type == MovementType::LANDING);
    CHECK_STR(ev[0].runway, "27");
    CHECK_STR(ev[0].callsign, "LOT3AB");
    CHECK_STR(ev[0].other_end, "WAW");
  }
  tr.tick(t + 1000, 1797080061, ev, &routes);
  CHECK(ev.size() == 1);  // reported once

  // Take-off of the same aircraft later.
  ev.clear();
  t += 1800000;
  double dlat, dlon;
  destination(ap.runway_ends[0].lat, ap.runway_ends[0].lon, 271, 3, dlat, dlon);
  tr.merge_adsb({make_ac("48AE01", "LOT3AB", dlat, dlon, 675 + 1500, 271, 2200, 160, t)});
  tr.tick(t, 1797082000, ev, &routes);
  CHECK(ev.size() == 1 && ev[0].type == MovementType::TAKEOFF);
  if (!ev.empty()) CHECK_STR(ev[0].other_end, "RZE");
  tr.tick(t + 1000, 1797082001, ev, &routes);
  CHECK(ev.size() == 1);

  // Go-around: final, then climbing away without touching down.
  Traffic tr2;
  tr2.set_home(HOME_LAT, HOME_LON);
  tr2.set_range_km(50);
  tr2.set_airport(&ap);
  ev.clear();
  t = 1000;
  destination(t27.lat, t27.lon, norm360(t27.heading + 180), 3, lat, lon);
  tr2.merge_adsb({make_ac("48AE09", "WZZ4TK", lat, lon, 675 + 900, t27.heading, -700, 140, t)});
  tr2.tick(t, 1797080000, ev, nullptr);
  t += 40000;
  destination(t27.lat, t27.lon, t27.heading, 1.5, lat, lon);
  tr2.merge_adsb({make_ac("48AE09", "WZZ4TK", lat, lon, 675 + 1200, t27.heading, 1500, 150, t)});
  tr2.tick(t, 1797080040, ev, nullptr);
  CHECK(ev.size() == 1 && ev[0].type == MovementType::GO_AROUND);
  t += 10000;
  tr2.merge_adsb({make_ac("48AE09", "WZZ4TK", lat, lon, 675 + 1700, t27.heading, 1500, 150, t)});
  tr2.tick(t, 1797080050, ev, nullptr);
  CHECK(ev.size() == 1);  // no extra take-off

  // Lost from coverage on short final: counted as a landing when it expires.
  Traffic tr3;
  tr3.set_home(HOME_LAT, HOME_LON);
  tr3.set_range_km(50);
  tr3.set_airport(&ap);
  tr3.set_timeouts(60000, 120000);
  ev.clear();
  destination(t27.lat, t27.lon, norm360(t27.heading + 180), 3, lat, lon);
  tr3.merge_adsb({make_ac("48AE10", "RCH455", lat, lon, 675 + 800, t27.heading, -600, 130, 1000)});
  tr3.tick(1000, 1797080000, ev, nullptr);
  CHECK(ev.empty());
  tr3.tick(70000, 1797080069, ev, nullptr);
  CHECK(ev.size() == 1 && ev[0].type == MovementType::LANDING);
  CHECK(tr3.visible().empty());
}

TEST(test_traffic_merge) {
  Traffic tr;
  tr.set_home(HOME_LAT, HOME_LON);
  tr.set_range_km(25);
  std::vector<Movement> ev;
  // OGN glider, then the same ICAO address from ADS-B: one aircraft, ADS-B wins.
  Aircraft g;
  copy_str(g.id, "49D51E");
  g.source = Source::OGN;
  g.kind = Kind::GA;
  g.lat = 50.0;
  g.lon = 21.9;
  g.alt_ft = 2000;
  g.seen_ms = 1000;
  tr.update_ogn(g);
  Aircraft s = g;
  s.source = Source::ADSB;
  copy_str(s.callsign, "SPKTA");
  s.seen_ms = 2000;
  tr.merge_adsb({s});
  g.seen_ms = 3000;
  g.alt_ft = 9999;
  tr.update_ogn(g);  // ignored: ADS-B is fresh
  tr.tick(3000, 0, ev, nullptr);
  CHECK(tr.visible().size() == 1);
  CHECK(tr.visible()[0].source == Source::ADSB);
  CHECK(tr.visible()[0].alt_ft == 2000);
  CHECK_STR(tr.visible()[0].callsign, "SPKTA");

  // Out of range: kept internally but not visible; sorted by distance.
  Aircraft far = s;
  copy_str(far.id, "48FFFF");
  far.lat = 50.25;  // ~30 km north
  far.seen_ms = 3000;
  Aircraft near = s;
  copy_str(near.id, "48EEEE");
  near.lat = HOME_LAT + 0.01;
  near.lon = HOME_LON;
  near.seen_ms = 3000;
  tr.merge_adsb({far, near});
  tr.tick(3000, 0, ev, nullptr);
  CHECK(tr.visible().size() == 2);
  CHECK_STR(tr.visible()[0].id, "48EEEE");
  CHECK(tr.find_visible("48FFFF") == nullptr);

  // Trails and altitude history grow with time; stale targets expire.
  tr.tick(20000, 0, ev, nullptr);
  CHECK(tr.visible()[0].trail_n == 2);
  tr.tick(200000, 0, ev, nullptr);
  CHECK(tr.visible().empty());
}

// ---------------------------------------------------------------- alerts

TEST(test_alerts) {
  Airport ap = eprz();
  AlertManager mgr;
  FeedStatus feeds;
  AlertOptions opt;
  std::vector<Aircraft> vis;
  std::vector<Notam> notams;
  const int64_t now = 1797080000;

  Aircraft e = make_ac("48AE09", "WZZ4TK", 50.0, 21.5, 21000, 90, -2400, 300, 0);
  e.emergency = Emergency::GENERAL;
  e.type[0] = 'A';
  e.type[1] = '3';
  e.type[2] = '2';
  e.type[3] = '1';
  e.dist_km = 38;
  e.bearing = 270;
  vis.push_back(e);
  Aircraft m = make_ac("AE07E1", "RCH871", 50.0, 22.0, 12000, 300, 0, 300, 0);
  copy_str(m.type, "C17");
  m.military = true;
  vis.push_back(m);
  Aircraft f = make_ac("AE0F16", "VIPER1", 50.0, 22.0, 20000, 300, 0, 400, 0);
  copy_str(f.type, "F16");
  f.military = true;
  f.military_alert_type = true;
  vis.push_back(f);

  build_alerts(mgr, vis, notams, ap, feeds, now, opt);
  CHECK(mgr.count(Severity::CRITICAL, false) == 1);
  CHECK(mgr.count(Severity::WARNING, false) == 2);  // emergency + air defence
  CHECK(mgr.count(Severity::INFO, false) == 3);
  const Alert *top = mgr.top_unacked(Severity::WARNING);
  CHECK(top != nullptr && top->key == "sq:48AE09");
  CHECK(top != nullptr && top->title == "WZZ4TK: sytuacja awaryjna (7700)");
  CHECK(top != nullptr && top->text == "A321, FL210, 38 km W");
  CHECK(mgr.take_new().size() == 3);

  // Same picture again: nothing new.
  build_alerts(mgr, vis, notams, ap, feeds, now + 1, opt);
  CHECK(mgr.take_new().empty());
  mgr.ack_all();
  CHECK(mgr.top_unacked(Severity::INFO) == nullptr);

  // Emergency over: alert removed.
  vis.erase(vis.begin());
  build_alerts(mgr, vis, notams, ap, feeds, now + 2, opt);
  CHECK(mgr.count(Severity::CRITICAL, false) == 0);

  // NOTAM closure: announced as WARNING beforehand, CRITICAL when active.
  Notam n;
  copy_str(n.id, "A1873/26");
  copy_str(n.location, "EPRZ");
  copy_str(n.qcode, "FALC");
  copy_str(n.text, "AD CLSD");
  classify_notam(n, "EPRZ", true);
  n.start = now + 1800;
  n.end = now + 9000;
  notams.push_back(n);
  build_alerts(mgr, vis, notams, ap, feeds, now + 3, opt);
  const Alert *na = nullptr;
  for (const Alert &a : mgr.items())
    if (a.key == "notam:A1873/26") na = &a;
  CHECK(na != nullptr && na->severity == Severity::WARNING);
  CHECK(na != nullptr && na->title == "Zaplanowane: Lotnisko zamknięte");
  mgr.take_new();
  build_alerts(mgr, vis, notams, ap, feeds, now + 1900, opt);
  auto news = mgr.take_new();
  CHECK(news.size() == 1 && news[0].severity == Severity::CRITICAL);  // escalation is reported again

  // Feed failures.
  feeds.adsb_failures = 3;
  feeds.adsb_last_status = 429;
  build_alerts(mgr, vis, notams, ap, feeds, now + 1901, opt);
  bool feed = false;
  for (const Alert &a : mgr.items())
    if (a.key == "feed:adsb") feed = true;
  CHECK(feed);

  // Manual alert from Home Assistant, with expiry; survives rebuilds.
  mgr.set_manual("test", Severity::CRITICAL, "Alarm RCB", "Komunikat", now, now + 100);
  build_alerts(mgr, vis, notams, ap, feeds, now + 50, opt);
  CHECK(mgr.top() != nullptr && mgr.top()->severity == Severity::CRITICAL);
  bool manual = false;
  for (const Alert &a : mgr.items())
    if (a.key == "ha:test") manual = true;
  CHECK(manual);
  build_alerts(mgr, vis, notams, ap, feeds, now + 101, opt);
  manual = false;
  for (const Alert &a : mgr.items())
    if (a.key == "ha:test") manual = true;
  CHECK(!manual);
  mgr.set_manual("x", Severity::INFO, "a", "b", now, 0);
  mgr.clear_manual("");
  for (const Alert &a : mgr.items()) CHECK(!a.manual);
}

// ---------------------------------------------------------------- touch

TEST(test_gesture) {
  GestureRecognizer g;
  // Tap with a little resistive jitter.
  g.down(100, 100, 0);
  g.move(104, 97, 40);
  Gesture t = g.up(120);
  CHECK(t.type == GestureType::TAP);
  CHECK(t.x == 100 && t.y == 100);

  // Swipe left / right / up / down.
  g.down(200, 150, 0);
  g.move(150, 155, 60);
  g.move(90, 160, 120);
  CHECK(g.up(180).type == GestureType::SWIPE_LEFT);
  g.down(30, 150, 0);
  g.move(150, 140, 100);
  CHECK(g.up(150).type == GestureType::SWIPE_RIGHT);
  g.down(120, 250, 0);
  g.move(125, 150, 100);
  CHECK(g.up(150).type == GestureType::SWIPE_UP);
  g.down(120, 60, 0);
  g.move(118, 200, 100);
  CHECK(g.up(150).type == GestureType::SWIPE_DOWN);

  // Diagonal or too short: nothing.
  g.down(50, 50, 0);
  g.move(110, 110, 100);
  CHECK(g.up(150).type == GestureType::NONE);
  g.down(50, 50, 0);
  g.move(80, 52, 100);
  CHECK(g.up(150).type == GestureType::NONE);

  // Long press fires once while held, release gives nothing more.
  g.down(60, 60, 1000);
  CHECK(g.poll(1500).type == GestureType::NONE);
  g.move(63, 62, 1600);
  CHECK(g.poll(1850).type == GestureType::LONG_PRESS);
  CHECK(g.poll(1900).type == GestureType::NONE);
  CHECK(g.up(2000).type == GestureType::NONE);
  // Long hold without polling still counts as a long press on release.
  g.down(60, 60, 0);
  CHECK(g.up(900).type == GestureType::LONG_PRESS);
  // Moved finger never becomes a long press.
  g.down(60, 60, 0);
  g.move(120, 60, 100);
  CHECK(g.poll(1000).type == GestureType::NONE);
  CHECK(g.up(1100).type == GestureType::SWIPE_RIGHT);
  // Up without down.
  CHECK(g.up(10).type == GestureType::NONE);
}

TEST(test_layout) {
  int x, y;
  CHECK(radar_project(HOME_LAT, HOME_LON, 25, HOME_LAT, HOME_LON, x, y));
  CHECK(x == layout::RADAR_CX && y == layout::RADAR_CY);
  double lat, lon;
  destination(HOME_LAT, HOME_LON, 90, 12.5, lat, lon);  // half range, east
  CHECK(radar_project(HOME_LAT, HOME_LON, 25, lat, lon, x, y));
  CHECK(std::abs(x - (layout::RADAR_CX + layout::RADAR_R / 2)) <= 1);
  CHECK(std::abs(y - layout::RADAR_CY) <= 1);
  destination(HOME_LAT, HOME_LON, 0, 30, lat, lon);
  CHECK(!radar_project(HOME_LAT, HOME_LON, 25, lat, lon, x, y));

  std::vector<Aircraft> list;
  Aircraft a;
  destination(HOME_LAT, HOME_LON, 90, 12.5, a.lat, a.lon);
  list.push_back(a);
  destination(HOME_LAT, HOME_LON, 270, 12.5, a.lat, a.lon);
  list.push_back(a);
  CHECK(radar_hit(list, HOME_LAT, HOME_LON, 25, layout::RADAR_CX + layout::RADAR_R / 2 + 6, layout::RADAR_CY - 5) == 0);
  CHECK(radar_hit(list, HOME_LAT, HOME_LON, 25, layout::RADAR_CX - layout::RADAR_R / 2, layout::RADAR_CY + 10) == 1);
  CHECK(radar_hit(list, HOME_LAT, HOME_LON, 25, layout::RADAR_CX, layout::RADAR_CY - 80) == -1);

  CHECK(list_row_hit(layout::LIST_Y0 - 1, 0, 5) == -1);
  CHECK(list_row_hit(layout::LIST_Y0 + 1, 0, 5) == 0);
  CHECK(list_row_hit(layout::LIST_Y0 + layout::LIST_ROW_H * 2 + 3, 3, 9) == 5);
  CHECK(list_row_hit(layout::LIST_Y0 + layout::LIST_ROW_H * 4 + 3, 0, 4) == -1);
  CHECK(alert_card_hit(layout::ALERT_Y0 + 10, 0, 3) == 0);
  CHECK(alert_card_hit(layout::ALERT_Y0 + layout::ALERT_CARD_H + 2, 0, 3) == -1);  // in the gap
  CHECK(alert_card_hit(layout::ALERT_Y0 + layout::ALERT_CARD_H + layout::ALERT_GAP + 1, 1, 3) == 2);
}

// ---------------------------------------------------------------- airport lookup

TEST(test_airport_info) {
  // Real answer of https://aviationweather.gov/api/data/airport?ids=EPKK,EPRZ&format=json (12 Dec 2026).
  const char *json = R"([{"icaoId":"EPKK","iataId":"KRK","faaId":null,"name":"KRAKOW/J PAUL II INTERNATIONAL","state":"ML","country":"PL","source":"Intl","type":"ARP","lat":50.0766,"lon":19.7892,"elev":237,"magdec":"--","owner":"P","rwyNum":"1","rwyLength":"L","rwyType":"H","services":"S","tower":"T","beacon":null,"passengers":"7390","freqs":"ATIS,126.13;TWR,123.25","priority":"2","runways":[{"id":"07/25","dimension":"8366x197","surface":"H","alignment":72}]},
{"icaoId":"EPRZ","iataId":"RZE","faaId":null,"name":"RZESZOW/JASIONKA AIRPORT","state":"PP","country":"PL","source":"Intl","type":"ARP","lat":50.1101,"lon":22.0255,"elev":206,"magdec":"--","owner":"P","rwyNum":"1","rwyLength":"L","rwyType":"H","services":"S","tower":"T","beacon":null,"freqs":"ATIS,124.95;TWR,126.8","priority":"2","runways":[{"id":"09/27","dimension":"10499x148","surface":"H","alignment":85}]}])";
  JsonDocument filter, doc;
  airport_info_build_filter(filter);
  StringReader r(json);
  std::vector<Airport> aps;
  std::vector<FrequencyList> fl;
  for_each_array_element(r, doc, filter, [&](JsonObject o) {
    Airport ap;
    FrequencyList f;
    if (parse_airport_info(o, ap, f, 6.0f)) {
      aps.push_back(ap);
      fl.push_back(f);
    }
  }, 5);
  CHECK(aps.size() == 2);
  if (aps.size() < 2) return;
  const Airport &krk = aps[0];
  CHECK(krk.icao == "EPKK");
  CHECK(krk.iata == "KRK");
  CHECK(krk.name == "Krakow");
  CHECK(krk.elevation_ft == 778);
  CHECK(krk.runway_ends.size() == 2);
  CHECK(krk.runway_ends[0].name == "07");
  CHECK(krk.runway_ends[1].name == "25");
  CHECK_NEAR(krk.runway_ends[0].heading, 78, 0.5);
  CHECK_NEAR(distance_km(krk.runway_ends[0].lat, krk.runway_ends[0].lon, krk.runway_ends[1].lat, krk.runway_ends[1].lon),
             2.55, 0.02);
  CHECK_NEAR(distance_km(krk.lat, krk.lon, 50.0766, 19.7892), 0, 0.01);
  CHECK(fl[0].size() == 3);
  CHECK(fl[0][0].first == "ATIS" && fl[0][0].second == "126.130");
  CHECK(fl[0][1].first == "TWR" && fl[0][1].second == "123.250");
  CHECK(fl[0][2].second == "121.500");

  // Synthesised EPRZ runway lands close to the surveyed one.
  const Airport &rze = aps[1];
  Airport real = eprz();
  CHECK_NEAR(rze.runway_ends[1].heading, real.runway_ends[1].heading, 1.0);
  CHECK(distance_km(rze.runway_ends[1].lat, rze.runway_ends[1].lon, real.runway_ends[1].lat, real.runway_ends[1].lon) < 0.3);
  CHECK(distance_km(rze.runway_ends[0].lat, rze.runway_ends[0].lon, real.runway_ends[0].lat, real.runway_ends[0].lon) < 0.3);
  CHECK(rze.name == "Rzeszow/Jasionka Airport" || rze.name == "Rzeszow");
}

// ---------------------------------------------------------------- PAŻP airspace use plan

static std::vector<Zone> zones_for(double lat, double lon, double max_km, int64_t now) {
  JsonDocument filter, doc;
  airspace_build_filter(filter);
  StringReader r(AIRSPACE_SAMPLE);
  std::vector<Zone> out;
  for_each_array_element(r, doc, filter, [&](JsonObject o) {
    Zone z;
    if (parse_zone(o, lat, lon, max_km, now, z)) out.push_back(z);
  }, 50);
  return out;
}

static const Zone *zone_named(const std::vector<Zone> &v, const char *d) {
  for (const Zone &z : v)
    if (strcmp(z.designator, d) == 0) return &z;
  return nullptr;
}

TEST(test_airspace) {
  CHECK(zone_level_ft("GND") == 0);
  CHECK(zone_level_ft("A061") == 6100);
  CHECK(zone_level_ft("F095") == 9500);
  const int64_t noon = parse_iso8601("2026-12-12T12:00:00Z");
  auto v = zones_for(49.9823, 21.8690, 100, noon);
  CHECK(v.size() == 3);
  const Zone *z694 = zone_named(v, "EPTR694");
  const Zone *r135 = zone_named(v, "EPR135");
  const Zone *t130 = zone_named(v, "EPTR130B");
  CHECK(z694 && r135 && t130);
  if (!z694 || !r135 || !t130) return;
  CHECK_NEAR(z694->dist_km, 22.4, 0.2);
  CHECK(!z694->inside);
  CHECK(strcmp(z694->type, "TRA") == 0);
  CHECK(strcmp(z694->lower, "F145") == 0 && strcmp(z694->upper, "F285") == 0);
  CHECK(!z694->activated);
  CHECK(z694->n >= 3 && z694->n <= ZONE_PTS);
  CHECK(strcmp(r135->type, "ADHOC") == 0);
  CHECK(r135->activated);
  CHECK(strcmp(r135->remarks, "NOT.D8667/26") == 0);
  CHECK_NEAR(r135->dist_km, 50.5, 0.3);
  CHECK(zone_active(*r135, noon));
  CHECK(zone_severity(*r135, noon) == Severity::INFO);  // 50 km away
  CHECK(strcmp(t130->unit, "ZZSG") == 0);

  CHECK(zones_for(49.9823, 21.8690, 30, noon).size() == 1);

  // Inside EPTR130B (its centroid) and inside EPR135.
  auto in = zones_for(49.466188, 21.677141, 10, noon);
  const Zone *t = zone_named(in, "EPTR130B");
  CHECK(t != nullptr && t->inside && t->dist_km == 0);
  auto in2 = zones_for(51.598055, 23.311900, 10, noon);
  const Zone *r = zone_named(in2, "EPR135");
  CHECK(r != nullptr && r->inside);
  if (r) CHECK(zone_severity(*r, noon) == Severity::WARNING);

  // After the reservations end (06:00Z next day) nothing is left; before: upcoming within 24 h is kept.
  CHECK(zones_for(49.9823, 21.8690, 100, parse_iso8601("2026-12-13T07:00:00Z")).empty());
  auto early = zones_for(49.9823, 21.8690, 100, parse_iso8601("2026-12-12T01:00:00Z"));
  CHECK(early.size() == 3);
  if (!early.empty()) CHECK(!zone_active(early[0], parse_iso8601("2026-12-12T01:00:00Z")));
}

int main() {
  RUN(test_geo);
  RUN(test_classify);
  RUN(test_adsb);
  RUN(test_ogn);
  RUN(test_metar);
  RUN(test_notam);
  RUN(test_routes);
  RUN(test_phase);
  RUN(test_movements);
  RUN(test_traffic_merge);
  RUN(test_alerts);
  RUN(test_gesture);
  RUN(test_layout);
  RUN(test_airport_info);
  RUN(test_airspace);
  printf("\n%d checks, %d failed\n", g_checks, g_failed);
  return g_failed == 0 ? 0 : 1;
}
