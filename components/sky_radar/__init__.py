"""Sky radar: nearby air traffic, airport status and aviation alerts on a small TFT."""

import esphome.codegen as cg
from esphome import automation
from esphome.components import esp32, font, time
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    CONF_INTERVAL,
    CONF_LATITUDE,
    CONF_LONGITUDE,
    CONF_NAME,
    CONF_PORT,
    CONF_TIME_ID,
    CONF_TRIGGER_ID,
    CONF_URL,
)

CODEOWNERS = ["@mryndak"]
DEPENDENCIES = ["network", "display"]
AUTO_LOAD = ["json"]

sky_radar_ns = cg.esphome_ns.namespace("sky_radar")
SkyRadar = sky_radar_ns.class_("SkyRadar", cg.Component)
AlertTrigger = sky_radar_ns.class_(
    "AlertTrigger",
    automation.Trigger.template(cg.std_string, cg.std_string, cg.std_string, cg.std_string),
)
MovementTrigger = sky_radar_ns.class_(
    "MovementTrigger",
    automation.Trigger.template(cg.std_string, cg.std_string, cg.std_string, cg.std_string),
)

CONF_ENABLED = "enabled"
CONF_HOST = "host"
CONF_RANGE = "range"
CONF_FONT_SMALL = "font_small"
CONF_FONT_MEDIUM = "font_medium"
CONF_FONT_LARGE = "font_large"
CONF_FONT_XLARGE = "font_xlarge"
CONF_ADSB = "adsb"
CONF_OGN = "ogn"
CONF_METAR = "metar"
CONF_NOTAM = "notam"
CONF_API_KEY = "api_key"
CONF_LOCATIONS = "locations"
CONF_ROUTES = "routes"
CONF_AIRPORT = "airport"
CONF_ICAO = "icao"
CONF_IATA = "iata"
CONF_ELEVATION = "elevation"
CONF_RUNWAYS = "runways"
CONF_END_A = "end_a"
CONF_END_B = "end_b"
CONF_FREQUENCIES = "frequencies"
CONF_MAGNETIC_DECLINATION = "magnetic_declination"
CONF_MHZ = "mhz"
CONF_TOUCHSCREEN_ID = "touchscreen_id"
CONF_BACKLIGHT_ID = "backlight_id"
CONF_ALERTS = "alerts"
CONF_MILITARY_INFO = "military_info"
CONF_AIR_DEFENCE_WARNING = "air_defence_warning"
CONF_ON_ALERT = "on_alert"
CONF_AIRSPACE = "airspace"
DEFAULT_AIRSPACE_URL = "https://airspace.pansa.pl/map-configuration/uup"
CONF_DISPLAY_ID = "display_id"
CONF_SWEEP = "sweep"
CONF_PERIOD = "period"
CONF_FRAME_INTERVAL = "frame_interval"
CONF_ON_MOVEMENT = "on_movement"

DEFAULT_ADSB_URL = "https://api.adsb.lol/v2/point/{lat}/{lon}/{radius}"
DEFAULT_METAR_URL = "https://aviationweather.gov/api/data/metar?ids={icao}&format=json"
DEFAULT_NOTAM_URL = (
    "https://applications.icao.int/dataservices/api/notams-realtime-list"
    "?api_key={api_key}&format=json&locations={locations}"
)
DEFAULT_ROUTES_URL = "https://api.adsbdb.com/v0/callsign/{callsign}"


_latitude = cv.float_range(min=-90, max=90)
_longitude = cv.float_range(min=-180, max=180)


def _upper(value):
    return str(value).upper()


def _runway_end(value):
    return cv.Schema(
        {
            cv.Required(CONF_NAME): cv.string_strict,
            cv.Required(CONF_LATITUDE): _latitude,
            cv.Required(CONF_LONGITUDE): _longitude,
        }
    )(value)


RUNWAY_SCHEMA = cv.Schema({cv.Required(CONF_END_A): _runway_end, cv.Required(CONF_END_B): _runway_end})

# Defaults: Rzeszów-Jasionka (EPRZ). Thresholds from the airport's infrastructure document;
# frequencies from secondary sources: check them against AIP Poland AD 2.18.
EPRZ_RUNWAYS = [
    {
        CONF_END_A: {CONF_NAME: "09", CONF_LATITUDE: 50.110186, CONF_LONGITUDE: 22.001544},
        CONF_END_B: {CONF_NAME: "27", CONF_LATITUDE: 50.109594, CONF_LONGITUDE: 22.046272},
    }
]
EPRZ_FREQUENCIES = [
    {CONF_NAME: "TWR", CONF_MHZ: "126.805"},
    {CONF_NAME: "ATIS", CONF_MHZ: "124.955"},
    {CONF_NAME: "DEL", CONF_MHZ: "121.805"},
    {CONF_NAME: "AWARYJNA", CONF_MHZ: "121.500"},
]

FREQUENCY_SCHEMA = cv.Schema(
    {
        cv.Required(CONF_NAME): cv.string_strict,
        cv.Required(CONF_MHZ): cv.All(cv.string_strict, cv.Length(max=8)),
    }
)

AIRPORT_SCHEMA = cv.Schema(
    {
        cv.Optional(CONF_ICAO, default="EPRZ"): cv.All(cv.string_strict, cv.Length(min=4, max=4), _upper),
        cv.Optional(CONF_IATA, default="RZE"): cv.All(cv.string_strict, cv.Length(max=3), _upper),
        cv.Optional(CONF_NAME, default="Rzeszów-Jasionka"): cv.string_strict,
        cv.Optional(CONF_ELEVATION, default=675): cv.int_range(min=-1500, max=15000),  # feet
        cv.Optional(CONF_RUNWAYS, default=EPRZ_RUNWAYS): cv.All(cv.ensure_list(RUNWAY_SCHEMA), cv.Length(min=1, max=4)),
        # Used for airports looked up at run time (their runway alignment is magnetic). ~6°E in Poland.
        cv.Optional(CONF_MAGNETIC_DECLINATION, default=6.0): cv.float_range(min=-30, max=30),
        cv.Optional(CONF_FREQUENCIES, default=EPRZ_FREQUENCIES): cv.All(
            cv.ensure_list(FREQUENCY_SCHEMA), cv.Length(max=6)
        ),
    }
)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(SkyRadar),
        cv.Required(CONF_LATITUDE): _latitude,
        cv.Required(CONF_LONGITUDE): _longitude,
        cv.Optional(CONF_RANGE, default=25): cv.float_range(min=2, max=250),  # km
        cv.Required(CONF_TIME_ID): cv.use_id(time.RealTimeClock),
        cv.Required(CONF_FONT_SMALL): cv.use_id(font.Font),
        cv.Required(CONF_FONT_MEDIUM): cv.use_id(font.Font),
        cv.Required(CONF_FONT_LARGE): cv.use_id(font.Font),
        cv.Required(CONF_FONT_XLARGE): cv.use_id(font.Font),
        cv.Optional(CONF_TOUCHSCREEN_ID): cv.use_id(cg.esphome_ns.namespace("touchscreen").class_("Touchscreen")),
        # Display refreshed by the component (set its update_interval to never): radar sweep animation.
        cv.Optional(CONF_DISPLAY_ID): cv.use_id(cg.esphome_ns.namespace("display").class_("Display")),
        cv.Optional(CONF_SWEEP, default={}): cv.Schema(
            {
                cv.Optional(CONF_ENABLED, default=True): cv.boolean,
                cv.Optional(CONF_PERIOD, default="4s"): cv.All(
                    cv.positive_time_period_milliseconds, cv.Range(min=cv.TimePeriod(seconds=1))
                ),
                cv.Optional(CONF_FRAME_INTERVAL, default="125ms"): cv.All(
                    cv.positive_time_period_milliseconds, cv.Range(min=cv.TimePeriod(milliseconds=50))
                ),
            }
        ),
        cv.Optional(CONF_BACKLIGHT_ID): cv.use_id(cg.esphome_ns.namespace("light").class_("LightState")),
        cv.Optional(CONF_ADSB, default={}): cv.Schema(
            {
                cv.Optional(CONF_ENABLED, default=True): cv.boolean,
                cv.Optional(CONF_URL, default=DEFAULT_ADSB_URL): cv.string_strict,
                cv.Optional(CONF_INTERVAL, default="10s"): cv.All(
                    cv.positive_time_period_milliseconds, cv.Range(min=cv.TimePeriod(seconds=5))
                ),
            }
        ),
        cv.Optional(CONF_OGN, default={}): cv.Schema(
            {
                cv.Optional(CONF_ENABLED, default=True): cv.boolean,
                cv.Optional(CONF_HOST, default="aprs.glidernet.org"): cv.string_strict,
                cv.Optional(CONF_PORT, default=14580): cv.port,
            }
        ),
        cv.Optional(CONF_METAR, default={}): cv.Schema(
            {
                cv.Optional(CONF_ENABLED, default=True): cv.boolean,
                cv.Optional(CONF_URL, default=DEFAULT_METAR_URL): cv.string_strict,
                cv.Optional(CONF_INTERVAL, default="10min"): cv.All(
                    cv.positive_time_period_milliseconds, cv.Range(min=cv.TimePeriod(minutes=1))
                ),
            }
        ),
        cv.Optional(CONF_NOTAM, default={}): cv.Schema(
            {
                cv.Optional(CONF_URL, default=DEFAULT_NOTAM_URL): cv.string_strict,
                cv.Optional(CONF_API_KEY, default=""): cv.sensitive(cv.string),
                cv.Optional(CONF_LOCATIONS, default="EPWW"): cv.string,  # extra to the airport
                # ICAO gives 100 free calls in total: 12 h makes them last ~7 weeks.
                cv.Optional(CONF_INTERVAL, default="12h"): cv.All(
                    cv.positive_time_period_milliseconds, cv.Range(min=cv.TimePeriod(minutes=30))
                ),
                cv.Optional(CONF_ENABLED): cv.boolean,
            }
        ),
        # PAŻP airspace use plan (Poland): reserved / active zones, free and keyless.
        cv.Optional(CONF_AIRSPACE, default={}): cv.Schema(
            {
                cv.Optional(CONF_ENABLED, default=True): cv.boolean,
                cv.Optional(CONF_URL, default=DEFAULT_AIRSPACE_URL): cv.string_strict,
                cv.Optional(CONF_INTERVAL, default="10min"): cv.All(
                    cv.positive_time_period_milliseconds, cv.Range(min=cv.TimePeriod(minutes=2))
                ),
            }
        ),
        cv.Optional(CONF_ROUTES, default={}): cv.Schema(
            {
                cv.Optional(CONF_ENABLED, default=True): cv.boolean,
                cv.Optional(CONF_URL, default=DEFAULT_ROUTES_URL): cv.string_strict,
            }
        ),
        cv.Optional(CONF_AIRPORT, default={}): AIRPORT_SCHEMA,
        cv.Optional(CONF_ALERTS, default={}): cv.Schema(
            {
                cv.Optional(CONF_MILITARY_INFO, default=True): cv.boolean,
                cv.Optional(CONF_AIR_DEFENCE_WARNING, default=True): cv.boolean,
            }
        ),
        cv.Optional(CONF_ON_ALERT): automation.validate_automation(
            {cv.GenerateID(CONF_TRIGGER_ID): cv.declare_id(AlertTrigger)}
        ),
        cv.Optional(CONF_ON_MOVEMENT): automation.validate_automation(
            {cv.GenerateID(CONF_TRIGGER_ID): cv.declare_id(MovementTrigger)}
        ),
    }
).extend(cv.COMPONENT_SCHEMA)

CONFIG_SCHEMA = cv.All(CONFIG_SCHEMA, cv.only_on_esp32)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    esp32.request_http_client()
    esp32.require_certificate_bundle()

    cg.add(var.set_home(config[CONF_LATITUDE], config[CONF_LONGITUDE]))
    cg.add(var.set_range_km(config[CONF_RANGE]))
    cg.add(var.set_time(await cg.get_variable(config[CONF_TIME_ID])))
    cg.add(
        var.set_fonts(
            await cg.get_variable(config[CONF_FONT_SMALL]),
            await cg.get_variable(config[CONF_FONT_MEDIUM]),
            await cg.get_variable(config[CONF_FONT_LARGE]),
            await cg.get_variable(config[CONF_FONT_XLARGE]),
        )
    )
    if CONF_TOUCHSCREEN_ID in config:
        cg.add(var.set_touchscreen(await cg.get_variable(config[CONF_TOUCHSCREEN_ID])))
    if CONF_DISPLAY_ID in config:
        cg.add(var.set_display(await cg.get_variable(config[CONF_DISPLAY_ID])))
    sw = config[CONF_SWEEP]
    cg.add(var.set_sweep(sw[CONF_ENABLED], sw[CONF_PERIOD].total_milliseconds, sw[CONF_FRAME_INTERVAL].total_milliseconds))
    if CONF_BACKLIGHT_ID in config:
        cg.add(var.set_backlight(await cg.get_variable(config[CONF_BACKLIGHT_ID])))

    adsb = config[CONF_ADSB]
    cg.add(var.set_adsb(adsb[CONF_ENABLED], adsb[CONF_URL], adsb[CONF_INTERVAL].total_milliseconds))
    ogn = config[CONF_OGN]
    cg.add(var.set_ogn(ogn[CONF_ENABLED], ogn[CONF_HOST], ogn[CONF_PORT]))
    metar = config[CONF_METAR]
    cg.add(var.set_metar(metar[CONF_ENABLED], metar[CONF_URL], metar[CONF_INTERVAL].total_milliseconds))
    notam = config[CONF_NOTAM]
    # Without an API key the default ICAO URL cannot work; a custom URL may not need one.
    notam_enabled = notam.get(CONF_ENABLED, bool(notam[CONF_API_KEY]) or notam[CONF_URL] != DEFAULT_NOTAM_URL)
    cg.add(
        var.set_notam(
            notam_enabled,
            notam[CONF_URL],
            notam[CONF_API_KEY],
            notam[CONF_LOCATIONS],
            notam[CONF_INTERVAL].total_milliseconds,
        )
    )
    asp = config[CONF_AIRSPACE]
    cg.add(var.set_airspace(asp[CONF_ENABLED], asp[CONF_URL], asp[CONF_INTERVAL].total_milliseconds))
    routes = config[CONF_ROUTES]
    cg.add(var.set_routes(routes[CONF_ENABLED], routes[CONF_URL]))

    ap = config[CONF_AIRPORT]
    cg.add(var.set_airport(ap[CONF_ICAO], ap[CONF_IATA], ap[CONF_NAME], ap[CONF_ELEVATION]))
    for rw in ap[CONF_RUNWAYS]:
        a, b = rw[CONF_END_A], rw[CONF_END_B]
        cg.add(
            var.add_runway(
                a[CONF_NAME], a[CONF_LATITUDE], a[CONF_LONGITUDE], b[CONF_NAME], b[CONF_LATITUDE], b[CONF_LONGITUDE]
            )
        )
    cg.add(var.set_magnetic_declination(ap[CONF_MAGNETIC_DECLINATION]))
    for f in ap[CONF_FREQUENCIES]:
        cg.add(var.add_frequency(f[CONF_NAME], f[CONF_MHZ]))

    al = config[CONF_ALERTS]
    cg.add(var.set_alert_options(al[CONF_MILITARY_INFO], al[CONF_AIR_DEFENCE_WARNING]))

    for conf in config.get(CONF_ON_ALERT, []):
        trigger = cg.new_Pvariable(conf[CONF_TRIGGER_ID], var)
        await automation.build_automation(
            trigger,
            [(cg.std_string, "severity"), (cg.std_string, "title"), (cg.std_string, "text"), (cg.std_string, "key")],
            conf,
        )
    for conf in config.get(CONF_ON_MOVEMENT, []):
        trigger = cg.new_Pvariable(conf[CONF_TRIGGER_ID], var)
        await automation.build_automation(
            trigger,
            [(cg.std_string, "type"), (cg.std_string, "callsign"), (cg.std_string, "runway"), (cg.std_string, "other")],
            conf,
        )
