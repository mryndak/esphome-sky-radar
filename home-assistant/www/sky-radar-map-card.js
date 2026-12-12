/*
 * Sky Radar map card for Home Assistant.
 *
 * A Leaflet map (dark / light / satellite / OSM) with the Sky Radar overlay on top of it: range rings,
 * compass, rotating beam with blips lighting up as it passes, aircraft icons turned to their track, trails,
 * labels and a details panel for the selected flight - the same picture as the device's TFT screen.
 *
 * Data: a REST sensor polling api.adsb.lol (see packages/sky_radar_map.yaml), attribute `ac`.
 * Centre and range follow the Sky Radar device's number entities, so moving the radar in HA moves the map.
 *
 *   type: custom:sky-radar-map-card
 *   entity: sensor.sky_radar_ads_b
 *   latitude_entity: number.sky_radar_szerokosc_geograficzna
 *   longitude_entity: number.sky_radar_dlugosc_geograficzna
 *   range_entity: number.sky_radar_zasieg
 *   map_style: dark          # dark | light | satellite | osm
 *   height: 600              # px
 *   sweep: true
 *   sweep_period: 4          # s per revolution
 *   labels: 8                # labels for the N nearest aircraft
 *   trail: 20                # trail points per aircraft
 *   show_ground: false       # vehicles / aircraft on the ground
 */

const CARD_VERSION = "1.0.1";
const LEAFLET_VER = "1.9.4";
const LEAFLET_JS = `https://unpkg.com/leaflet@${LEAFLET_VER}/dist/leaflet.js`;
const LEAFLET_CSS = `https://unpkg.com/leaflet@${LEAFLET_VER}/dist/leaflet.css`;
const ROUTE_URL = "https://api.adsbdb.com/v0/callsign/";

const NM_KM = 1.852;
const FT_M = 0.3048;
const EARTH_KM = 6371.0;

const KINDS = {
  AIRLINE: { name: "rejsowy", color: "#22d3ee" },
  GA: { name: "GA", color: "#4ade80" },
  HELI: { name: "śmigłowiec", color: "#e879f9" },
  GLIDER: { name: "szybowiec", color: "#facc15" },
  PARA: { name: "paralotnia", color: "#f59e0b" },
  BALLOON: { name: "balon", color: "#f59e0b" },
  MILITARY: { name: "wojskowy", color: "#fb923c" },
  DRONE: { name: "dron", color: "#e2e8f0" },
  GROUND: { name: "naziemny", color: "#94a3b8" },
};
const EMERGENCY = "#ef4444";

const ESRI = "https://server.arcgisonline.com/ArcGIS/rest/services/";
const ESRI_ATTR = "Tiles &copy; Esri, HERE, Garmin, &copy; OpenStreetMap contributors";
// Keyless tile sources (CARTO basemaps now require an API key).
const STYLES = {
  dark: {
    label: "Ciemna",
    url: ESRI + "Canvas/World_Dark_Gray_Base/MapServer/tile/{z}/{y}/{x}",
    overlay: ESRI + "Canvas/World_Dark_Gray_Reference/MapServer/tile/{z}/{y}/{x}",
    attr: ESRI_ATTR,
    max: 16,
  },
  satellite: {
    label: "Satelita",
    url: ESRI + "World_Imagery/MapServer/tile/{z}/{y}/{x}",
    overlay: ESRI + "Reference/World_Boundaries_and_Places/MapServer/tile/{z}/{y}/{x}",
    attr: "Tiles &copy; Esri, Maxar, Earthstar Geographics",
    max: 18,
  },
  light: {
    label: "Jasna",
    url: ESRI + "Canvas/World_Light_Gray_Base/MapServer/tile/{z}/{y}/{x}",
    overlay: ESRI + "Canvas/World_Light_Gray_Reference/MapServer/tile/{z}/{y}/{x}",
    attr: ESRI_ATTR,
    max: 16,
  },
  osm: {
    label: "OSM",
    url: "https://tile.openstreetmap.org/{z}/{x}/{y}.png",
    attr: '&copy; <a href="https://www.openstreetmap.org/copyright">OpenStreetMap</a>',
    max: 19,
  },
};
const STYLE_ORDER = ["dark", "satellite", "light", "osm"];

// ---------------------------------------------------------------------------------------------- classification
// Port of components/sky_radar/classify.cpp so the card colours aircraft exactly like the TFT.

const MIL_PREFIXES = [
  "RCH", "CNV", "PLF", "NATO", "GAF", "BAF", "RRR", "IAM", "CFC", "ASCOT", "DUKE", "LAGR", "FORTE",
  "HOMER", "SAM", "SPAR", "REACH", "NAVY", "PAT", "HKY", "CTM", "FAF", "HUF", "CEF", "AME", "SVF",
  "MMF", "LITH", "QID", "BRK", "TOPCAT", "NCHO", "JAKE", "SHELL", "ETHYL", "POLO", "MAGMA", "ORDER", "FFRG",
];
const HELI_PREFIXES = [
  "EC", "AS3", "AS5", "AS6", "A109", "A119", "A129", "A139", "A149", "A169", "A189", "H160", "H60",
  "H47", "H64", "MI", "R22", "R44", "R66", "S76", "S92", "S61", "BK17", "EN28", "EN48", "NH90",
  "PUMA", "W3", "SW4", "G2CA", "B06", "B105", "B212", "B222", "B230", "B407", "B412", "B427", "B429",
  "B505", "UH1", "H269", "H500", "LYNX", "GAZL", "KMAX",
];

function isMilitaryCallsign(cs) {
  if (!cs) return false;
  return MIL_PREFIXES.some((p) => cs.startsWith(p) && (cs.length === p.length || /\d/.test(cs[p.length])));
}

function isMilitaryHex(hex) {
  if (!hex || hex.length < 6 || hex[0] === "~") return false;
  const v = parseInt(hex, 16);
  return (v >= 0xadf7c8 && v <= 0xafffff) || (v >= 0x43c000 && v <= 0x43cfff);
}

function isAirlineCallsign(cs) {
  return !!cs && /^[A-Z]{3}\d[A-Z0-9]{0,4}$/.test(cs) && !isMilitaryCallsign(cs);
}

function classify(a) {
  const cs = a.callsign;
  const cat = a.category || "";
  const type = a.type || "";
  if ((a.dbFlags & 1) || isMilitaryCallsign(cs) || isMilitaryHex(a.hex)) return "MILITARY";
  if (cat[0] === "B") {
    if (cat[1] === "1") return "GLIDER";
    if (cat[1] === "2") return "BALLOON";
    if (cat[1] === "3" || cat[1] === "4") return "PARA";
    if (cat[1] === "6") return "DRONE";
  }
  if (cat[0] === "C") return "GROUND";
  if (cat === "A7" || HELI_PREFIXES.some((p) => type.startsWith(p))) return "HELI";
  if (isAirlineCallsign(cs)) return "AIRLINE";
  if (cat[0] === "A" && "345".includes(cat[1]) && cs && !(a.reg && cs.startsWith(a.reg))) return "AIRLINE";
  return "GA";
}

// ---------------------------------------------------------------------------------------------- geo helpers

const rad = (d) => (d * Math.PI) / 180;
const deg = (r) => (r * 180) / Math.PI;

function distanceKm(lat1, lon1, lat2, lon2) {
  const dLat = rad(lat2 - lat1);
  const dLon = rad(lon2 - lon1);
  const h = Math.sin(dLat / 2) ** 2 + Math.cos(rad(lat1)) * Math.cos(rad(lat2)) * Math.sin(dLon / 2) ** 2;
  return 2 * EARTH_KM * Math.asin(Math.min(1, Math.sqrt(h)));
}

function bearingDeg(lat1, lon1, lat2, lon2) {
  const y = Math.sin(rad(lon2 - lon1)) * Math.cos(rad(lat2));
  const x =
    Math.cos(rad(lat1)) * Math.sin(rad(lat2)) - Math.sin(rad(lat1)) * Math.cos(rad(lat2)) * Math.cos(rad(lon2 - lon1));
  return (deg(Math.atan2(y, x)) + 360) % 360;
}

function destination(lat, lon, brg, km) {
  const d = km / EARTH_KM;
  const b = rad(brg);
  const la1 = rad(lat);
  const lo1 = rad(lon);
  const la2 = Math.asin(Math.sin(la1) * Math.cos(d) + Math.cos(la1) * Math.sin(d) * Math.cos(b));
  const lo2 = lo1 + Math.atan2(Math.sin(b) * Math.sin(d) * Math.cos(la1), Math.cos(d) - Math.sin(la1) * Math.sin(la2));
  return [deg(la2), ((deg(lo2) + 540) % 360) - 180];
}

const COMPASS = ["N", "NE", "E", "SE", "S", "SW", "W", "NW"];
const compass = (b) => COMPASS[Math.round(b / 45) % 8];

function fmtAlt(a) {
  if (a.ground) return "GND";
  if (a.alt == null) return "—";
  if (a.alt >= 6500) return `FL${String(Math.round(a.alt / 100)).padStart(3, "0")}`;
  return `${Math.round(a.alt / 10) * 10} ft`;
}

function fmtAltShort(a) {
  if (a.ground) return "GND";
  if (a.alt == null) return "";
  if (a.alt >= 6500) return `FL${Math.round(a.alt / 100)}`;
  return `${Math.round(a.alt / 100) * 100}`;
}

function isEmergency(a) {
  return ["7500", "7600", "7700"].includes(a.squawk) || (a.emergency && a.emergency !== "none");
}

const esc = (s) =>
  String(s ?? "").replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[c]);

// ---------------------------------------------------------------------------------------------- Leaflet loader

let leafletPromise = null;
function loadLeaflet() {
  if (window.L && window.L.map) return Promise.resolve(window.L);
  if (!leafletPromise) {
    leafletPromise = new Promise((resolve, reject) => {
      const s = document.createElement("script");
      s.src = LEAFLET_JS;
      s.async = true;
      s.onload = () => resolve(window.L);
      s.onerror = () => {
        leafletPromise = null;
        reject(new Error("Nie udało się wczytać Leaflet"));
      };
      document.head.appendChild(s);
    });
  }
  return leafletPromise;
}

// ---------------------------------------------------------------------------------------------- card

class SkyRadarMapCard extends HTMLElement {
  static getStubConfig() {
    return {
      entity: "sensor.sky_radar_ads_b",
      latitude_entity: "number.sky_radar_szerokosc_geograficzna",
      longitude_entity: "number.sky_radar_dlugosc_geograficzna",
      range_entity: "number.sky_radar_zasieg",
    };
  }

  setConfig(config) {
    if (!config.entity) throw new Error("Podaj `entity` — sensor REST z atrybutem `ac` (adsb.lol)");
    this._config = {
      latitude: 49.9823,
      longitude: 21.869,
      range_km: 40,
      map_style: "dark",
      height: 600,
      sweep: true,
      sweep_period: 4,
      labels: 8,
      trail: 20,
      show_ground: false,
      ...config,
    };
    this._style = localStorage.getItem("sky-radar-map-style") || this._config.map_style;
    if (!STYLES[this._style]) this._style = "dark";
    this._sweepOn = this._config.sweep;
    if (this._root) this._root.style.setProperty("--srm-height", `${this._config.height}px`);
  }

  getCardSize() {
    return Math.ceil((this._config?.height || 600) / 50);
  }

  getGridOptions() {
    return { columns: "full", rows: Math.ceil((this._config?.height || 600) / 56), min_rows: 6 };
  }

  constructor() {
    super();
    this._aircraft = [];
    this._trails = new Map();
    this._selected = null;
    this._routes = new Map();
    this._lastUpdate = null;
    this._dataTime = 0;
    this._raf = null;
    this._frameAt = 0;
  }

  connectedCallback() {
    if (!this._root) this._build();
    this._startLoop();
    if (this._map) setTimeout(() => this._map.invalidateSize(), 50);
  }

  disconnectedCallback() {
    if (this._raf) cancelAnimationFrame(this._raf);
    this._raf = null;
    if (this._ro) this._ro.disconnect();
    this._ro = null;
  }

  set hass(hass) {
    this._hass = hass;
    if (!this._root) this._build();
    const st = hass.states[this._config.entity];
    if (st && st.last_updated !== this._lastUpdate) {
      this._lastUpdate = st.last_updated;
      this._ingest(st);
    }
    this._updateCentre();
    this._renderInfo();
  }

  // ------------------------------------------------------------------------------------------ data

  _num(entity, fallback) {
    if (!entity || !this._hass) return fallback;
    const v = parseFloat(this._hass.states[entity]?.state);
    return Number.isFinite(v) ? v : fallback;
  }

  _centre() {
    const c = this._config;
    return {
      lat: this._num(c.latitude_entity, c.latitude),
      lon: this._num(c.longitude_entity, c.longitude),
      range: Math.max(1, this._num(c.range_entity, c.range_km)),
    };
  }

  _ingest(st) {
    const list = Array.isArray(st.attributes?.ac) ? st.attributes.ac : [];
    const nowMs = Number(st.attributes?.now) || Date.parse(st.last_updated) || Date.now();
    this._dataTime = Date.parse(st.last_updated) || Date.now();
    this._apiNow = nowMs;
    const seen = new Set();
    const out = [];
    for (const o of list) {
      if (typeof o.lat !== "number" || typeof o.lon !== "number" || !o.hex) continue;
      if ((o.seen_pos ?? 0) > 60) continue;
      const a = {
        hex: o.hex,
        callsign: (o.flight || "").trim(),
        reg: (o.r || "").trim(),
        type: (o.t || "").trim(),
        desc: o.desc || "",
        owner: o.ownOp || "",
        category: o.category || "",
        dbFlags: o.dbFlags || 0,
        lat: o.lat,
        lon: o.lon,
        ground: o.alt_baro === "ground",
        alt: typeof o.alt_baro === "number" ? o.alt_baro : typeof o.alt_geom === "number" ? o.alt_geom : null,
        gs: typeof o.gs === "number" ? o.gs : null,
        track: typeof o.track === "number" ? o.track : typeof o.true_heading === "number" ? o.true_heading : null,
        vs: typeof o.baro_rate === "number" ? o.baro_rate : typeof o.geom_rate === "number" ? o.geom_rate : null,
        squawk: o.squawk || "",
        emergency: o.emergency || "none",
        seenPos: o.seen_pos ?? 0,
        source: (o.type || "").startsWith("mlat") ? "MLAT" : (o.type || "").startsWith("tisb") ? "TIS-B" : "ADS-B",
      };
      a.kind = classify(a);
      if (a.kind === "GROUND" && !this._config.show_ground) continue;
      if (a.ground && !this._config.show_ground) continue;
      out.push(a);
      seen.add(a.hex);
      const t = this._trails.get(a.hex) || [];
      const last = t[t.length - 1];
      if (!last || last[0] !== a.lat || last[1] !== a.lon) t.push([a.lat, a.lon]);
      while (t.length > this._config.trail) t.shift();
      this._trails.set(a.hex, t);
    }
    for (const k of [...this._trails.keys()]) if (!seen.has(k)) this._trails.delete(k);
    this._aircraft = out;
    if (this._selected && !seen.has(this._selected)) this._selected = null;
    this._renderPanel();
  }

  // Dead reckoning between polls so the icons glide instead of jumping every 10 s.
  _position(a, now) {
    if (a.ground || a.gs == null || a.track == null || a.gs < 30) return [a.lat, a.lon];
    const dt = Math.min(30, (now - this._dataTime) / 1000 + Math.min(a.seenPos, 10));
    if (dt <= 0) return [a.lat, a.lon];
    return destination(a.lat, a.lon, a.track, (a.gs * NM_KM * dt) / 3600);
  }

  // ------------------------------------------------------------------------------------------ DOM

  _build() {
    this._root = this.attachShadow({ mode: "open" });
    this._root.innerHTML = `
      <link rel="stylesheet" href="${LEAFLET_CSS}">
      <style>${CSS}</style>
      <ha-card>
        <div class="wrap" style="--srm-height:${this._config.height}px">
          <div class="map"></div>
          <canvas class="overlay"></canvas>
          <div class="hud top-left">
            <div class="title"><span class="dot"></span><span class="ttl">SKY RADAR</span><span class="rng"></span></div>
            <div class="counts"></div>
          </div>
          <div class="hud top-right">
            <button class="btn" data-act="style" title="Styl mapy"></button>
            <button class="btn" data-act="sweep" title="Animacja wiązki">◔</button>
            <button class="btn" data-act="centre" title="Wyśrodkuj">⌖</button>
          </div>
          <div class="banner" hidden></div>
          <div class="panel" hidden></div>
          <div class="legend">
            ${["AIRLINE", "GA", "HELI", "GLIDER", "PARA", "MILITARY"]
              .map((k) => `<span><i style="background:${KINDS[k].color}"></i>${KINDS[k].name}</span>`)
              .join("")}
            <span><i style="background:${EMERGENCY}"></i>emergency</span>
          </div>
          <div class="err" hidden></div>
        </div>
      </ha-card>`;
    this._wrap = this._root.querySelector(".wrap");
    this._mapEl = this._root.querySelector(".map");
    this._canvas = this._root.querySelector(".overlay");
    this._panel = this._root.querySelector(".panel");
    this._banner = this._root.querySelector(".banner");
    this._root.querySelectorAll(".btn").forEach((b) => b.addEventListener("click", (e) => this._onButton(e)));
    this._panel.addEventListener("click", (e) => {
      if (e.target.closest(".close")) {
        this._selected = null;
        this._renderPanel();
      }
    });
    this._updateStyleButton();
    loadLeaflet()
      .then((L) => this._initMap(L))
      .catch((e) => this._showError(e.message));
  }

  _showError(msg) {
    const el = this._root.querySelector(".err");
    el.textContent = msg;
    el.hidden = false;
  }

  _initMap(L) {
    const c = this._centre();
    this._L = L;
    this._map = L.map(this._mapEl, {
      zoomControl: false,
      attributionControl: true,
      zoomSnap: 0.25,
      worldCopyJump: true,
    });
    L.control.zoom({ position: "bottomright" }).addTo(this._map);
    this._setTiles();
    this._fitRange(c);
    this._map.on("click", (e) => this._onMapClick(e));
    this._map.on("move zoom resize", () => this._draw(performance.now(), true));
    this._map.on("dragstart", () => (this._userMoved = true));
    this._map.on("zoomstart", () => {
      if (!this._fitting) this._userMoved = true;
    });
    // The card gets its final size only after the section grid lays out: refit until the user moves the map.
    this._ro = new ResizeObserver(() => {
      this._map.invalidateSize({ animate: false });
      if (!this._userMoved) this._fitRange(this._centre());
      this._draw(performance.now(), true);
    });
    this._ro.observe(this._wrap);
    this._startLoop();
  }

  _setTiles() {
    if (!this._map) return;
    const s = STYLES[this._style];
    if (this._tiles) this._map.removeLayer(this._tiles);
    const L = this._L;
    const layers = [L.tileLayer(s.url, { attribution: s.attr, maxZoom: 19, maxNativeZoom: s.max })];
    if (s.overlay) layers.push(L.tileLayer(s.overlay, { maxZoom: 19, maxNativeZoom: s.max, pane: "overlayPane" }));
    this._tiles = L.layerGroup(layers).addTo(this._map);
    this._wrap.dataset.style = this._style;
  }

  _fitRange(c) {
    if (!this._map) return;
    const n = destination(c.lat, c.lon, 0, c.range * 1.08);
    const s = destination(c.lat, c.lon, 180, c.range * 1.08);
    const e = destination(c.lat, c.lon, 90, c.range * 1.08);
    const w = destination(c.lat, c.lon, 270, c.range * 1.08);
    this._fitting = true;
    this._map.fitBounds(
      [
        [s[0], w[1]],
        [n[0], e[1]],
      ],
      { animate: false },
    );
    this._fitting = false;
    this._userMoved = false;
    this._fitted = `${c.lat.toFixed(4)},${c.lon.toFixed(4)},${c.range}`;
  }

  _updateCentre() {
    if (!this._map) return;
    const c = this._centre();
    const key = `${c.lat.toFixed(4)},${c.lon.toFixed(4)},${c.range}`;
    if (key !== this._fitted) this._fitRange(c);
  }

  _updateStyleButton() {
    const b = this._root.querySelector('[data-act="style"]');
    if (b) b.textContent = STYLES[this._style].label;
    const s = this._root.querySelector('[data-act="sweep"]');
    if (s) s.classList.toggle("off", !this._sweepOn);
  }

  _onButton(e) {
    const act = e.currentTarget.dataset.act;
    if (act === "style") {
      this._style = STYLE_ORDER[(STYLE_ORDER.indexOf(this._style) + 1) % STYLE_ORDER.length];
      localStorage.setItem("sky-radar-map-style", this._style);
      this._setTiles();
    } else if (act === "sweep") {
      this._sweepOn = !this._sweepOn;
    } else if (act === "centre") {
      this._fitRange(this._centre());
    }
    this._updateStyleButton();
    this._draw(performance.now(), true);
  }

  _onMapClick(e) {
    const p = e.containerPoint;
    const now = Date.now();
    let best = null;
    let bestD = 22;
    for (const a of this._aircraft) {
      const [la, lo] = this._position(a, now);
      const q = this._map.latLngToContainerPoint([la, lo]);
      const d = Math.hypot(q.x - p.x, q.y - p.y);
      if (d < bestD) {
        bestD = d;
        best = a;
      }
    }
    this._selected = best ? best.hex : null;
    this._renderPanel();
    this._draw(performance.now(), true);
  }

  // ------------------------------------------------------------------------------------------ info panels

  _renderInfo() {
    if (!this._root) return;
    const c = this._centre();
    const rng = this._root.querySelector(".rng");
    rng.textContent = `${Math.round(c.range)} km`;

    const counts = {};
    for (const a of this._aircraft) counts[a.kind] = (counts[a.kind] || 0) + 1;
    const groups = [
      ["AIRLINE", counts.AIRLINE || 0],
      ["GA", (counts.GA || 0) + (counts.HELI || 0)],
      ["GLIDER", (counts.GLIDER || 0) + (counts.PARA || 0) + (counts.BALLOON || 0)],
      ["MILITARY", counts.MILITARY || 0],
    ];
    const inRange = this._aircraft.filter((a) => distanceKm(c.lat, c.lon, a.lat, a.lon) <= c.range).length;
    this._root.querySelector(".counts").innerHTML =
      `<b>${inRange}</b> w zasięgu · ` +
      groups.map(([k, n]) => `<span style="color:${KINDS[k].color}">${n}</span>`).join(" / ");

    const st = this._hass?.states[this._config.entity];
    const age = st ? (Date.now() - Date.parse(st.last_updated)) / 1000 : 1e9;
    const dot = this._root.querySelector(".dot");
    dot.className = `dot ${!st || st.state === "unavailable" || age > 120 ? "bad" : age > 40 ? "warn" : "ok"}`;
    dot.title = st ? `Dane ADS-B sprzed ${Math.round(age)} s` : "Brak sensora ADS-B";

    // Alert banner from the device (text sensor "Alert"), like the banner under the TFT status bar.
    const alertEnt = this._config.alert_entity;
    const al = alertEnt ? this._hass?.states[alertEnt]?.state : "";
    const emerg = this._aircraft.find((a) => isEmergency(a));
    let text = "";
    let cls = "warn";
    if (emerg) {
      text = `SQUAWK ${emerg.squawk || emerg.emergency.toUpperCase()} — ${emerg.callsign || emerg.hex}`;
      cls = "crit";
    } else if (al && !["", "unknown", "unavailable", "-", "—", "brak"].includes(al.toLowerCase?.() ?? al)) {
      text = al;
    }
    this._banner.hidden = !text;
    this._banner.className = `banner ${cls}`;
    this._banner.textContent = text;
  }

  _renderPanel() {
    if (!this._panel) return;
    const a = this._aircraft.find((x) => x.hex === this._selected);
    if (!a) {
      this._panel.hidden = true;
      return;
    }
    const c = this._centre();
    const dist = distanceKm(c.lat, c.lon, a.lat, a.lon);
    const brg = bearingDeg(c.lat, c.lon, a.lat, a.lon);
    const color = isEmergency(a) ? EMERGENCY : KINDS[a.kind].color;
    const vs =
      a.vs == null || Math.abs(a.vs) < 200 ? "" : `<span class="${a.vs > 0 ? "up" : "dn"}">${a.vs > 0 ? "▲" : "▼"} ${Math.abs(Math.round(a.vs / 10) * 10)} ft/min</span>`;
    const route = this._route(a);
    const sq = a.squawk ? `<span class="${isEmergency(a) ? "sq-em" : ""}">${esc(a.squawk)}</span>` : "—";
    this._panel.hidden = false;
    this._panel.style.setProperty("--k", color);
    this._panel.innerHTML = `
      <button class="close" title="Zamknij">×</button>
      <div class="p-head">
        <span class="cs">${esc(a.callsign || a.reg || a.hex.toUpperCase())}</span>
        <span class="kind">${esc(KINDS[a.kind].name)}</span>
        <span class="src">${a.source}</span>
      </div>
      <div class="p-sub">${esc([a.type, a.desc, a.reg].filter(Boolean).join(" · ") || "—")}${a.owner ? ` · ${esc(a.owner)}` : ""}</div>
      <div class="p-route">${route}</div>
      <div class="grid">
        <div><label>Wysokość</label><b>${fmtAlt(a)}</b>${a.alt != null && !a.ground ? `<small>${Math.round(a.alt * FT_M)} m</small>` : ""}</div>
        <div><label>Pionowa</label><b>${vs || "—"}</b></div>
        <div><label>Prędkość</label><b>${a.gs != null ? `${Math.round(a.gs * NM_KM)} km/h` : "—"}</b>${a.gs != null ? `<small>${Math.round(a.gs)} kt</small>` : ""}</div>
        <div><label>Kurs</label><b>${a.track != null ? `${Math.round(a.track)}°` : "—"}</b></div>
        <div><label>Odległość</label><b>${dist.toFixed(1)} km</b></div>
        <div><label>Namiar</label><b>${Math.round(brg)}° ${compass(brg)}</b></div>
        <div><label>Squawk</label><b>${sq}</b></div>
        <div><label>ICAO</label><b>${esc(a.hex.toUpperCase())}</b></div>
      </div>
      <div class="links">
        <a href="https://globe.adsb.lol/?icao=${encodeURIComponent(a.hex)}" target="_blank" rel="noopener">adsb.lol ↗</a>
        ${a.callsign ? `<a href="https://www.flightradar24.com/${encodeURIComponent(a.callsign)}" target="_blank" rel="noopener">FR24 ↗</a>` : ""}
      </div>`;
  }

  _route(a) {
    if (!a.callsign || a.kind !== "AIRLINE") return "";
    const r = this._routes.get(a.callsign);
    if (r === undefined) {
      this._routes.set(a.callsign, null);
      fetch(ROUTE_URL + encodeURIComponent(a.callsign))
        .then((res) => (res.ok ? res.json() : null))
        .then((j) => {
          const fr = j?.response?.flightroute;
          this._routes.set(
            a.callsign,
            fr
              ? {
                  from: fr.origin?.iata_code || fr.origin?.icao_code,
                  fromCity: fr.origin?.municipality,
                  to: fr.destination?.iata_code || fr.destination?.icao_code,
                  toCity: fr.destination?.municipality,
                  airline: fr.airline?.name,
                }
              : false,
          );
          if (this._selected === a.hex) this._renderPanel();
        })
        .catch(() => this._routes.set(a.callsign, false));
      return `<span class="muted">trasa…</span>`;
    }
    if (!r) return "";
    return `${r.airline ? `<span class="muted">${esc(r.airline)}</span> ` : ""}<b>${esc(r.from)}</b> <span class="muted">${esc(
      r.fromCity || "",
    )}</span> → <b>${esc(r.to)}</b> <span class="muted">${esc(r.toCity || "")}</span>`;
  }

  // ------------------------------------------------------------------------------------------ overlay drawing

  _startLoop() {
    if (this._raf || !this.isConnected) return;
    const tick = (t) => {
      this._raf = requestAnimationFrame(tick);
      // ~25 fps with the beam on, 2 fps otherwise (dead-reckoning, blinking emergencies).
      const interval = this._sweepOn ? 40 : 500;
      if (t - this._frameAt >= interval) this._draw(t);
    };
    this._raf = requestAnimationFrame(tick);
  }

  _draw(t, force) {
    if (!this._map || !this._canvas) return;
    if (document.hidden && !force) return;
    this._frameAt = t;
    const cv = this._canvas;
    const w = this._wrap.clientWidth;
    const h = this._wrap.clientHeight;
    const dpr = window.devicePixelRatio || 1;
    if (cv.width !== Math.round(w * dpr) || cv.height !== Math.round(h * dpr)) {
      cv.width = Math.round(w * dpr);
      cv.height = Math.round(h * dpr);
      cv.style.width = `${w}px`;
      cv.style.height = `${h}px`;
    }
    const g = cv.getContext("2d");
    g.setTransform(dpr, 0, 0, dpr, 0, 0);
    g.clearRect(0, 0, w, h);

    const c = this._centre();
    const map = this._map;
    const ctr = map.latLngToContainerPoint([c.lat, c.lon]);
    const north = map.latLngToContainerPoint(destination(c.lat, c.lon, 0, c.range));
    const R = Math.max(10, ctr.y - north.y);
    const kmPx = R / c.range;
    const sat = this._style === "satellite" || this._style === "dark";
    const ring = sat ? "rgba(74,222,128,0.55)" : "rgba(21,128,61,0.65)";
    const ringDim = sat ? "rgba(74,222,128,0.25)" : "rgba(21,128,61,0.3)";

    // Darken everything outside the radar range so the radar disc stands out on the map.
    g.save();
    g.fillStyle = this._style === "light" || this._style === "osm" ? "rgba(255,255,255,0.45)" : "rgba(5,8,12,0.55)";
    g.beginPath();
    g.rect(0, 0, w, h);
    g.arc(ctr.x, ctr.y, R, 0, Math.PI * 2, true);
    g.fill("evenodd");
    g.restore();

    // Range rings every 1/3 of the range, with labels.
    g.lineWidth = 1;
    for (let i = 1; i <= 3; i++) {
      const r = (R * i) / 3;
      g.strokeStyle = i === 3 ? ring : ringDim;
      g.setLineDash(i === 3 ? [] : [4, 4]);
      g.beginPath();
      g.arc(ctr.x, ctr.y, r, 0, Math.PI * 2);
      g.stroke();
      this._text(g, `${Math.round((c.range * i) / 3)} km`, ctr.x + r * 0.707 + 3, ctr.y - r * 0.707 - 3, ring, 11, "left");
    }
    g.setLineDash([]);
    // Cross hair and compass ticks.
    g.strokeStyle = ringDim;
    g.beginPath();
    g.moveTo(ctr.x - R, ctr.y);
    g.lineTo(ctr.x + R, ctr.y);
    g.moveTo(ctr.x, ctr.y - R);
    g.lineTo(ctr.x, ctr.y + R);
    g.stroke();
    g.strokeStyle = ring;
    for (let b = 0; b < 360; b += 10) {
      const a = rad(b - 90);
      const len = b % 90 === 0 ? 10 : b % 30 === 0 ? 6 : 3;
      g.beginPath();
      g.moveTo(ctr.x + Math.cos(a) * R, ctr.y + Math.sin(a) * R);
      g.lineTo(ctr.x + Math.cos(a) * (R - len), ctr.y + Math.sin(a) * (R - len));
      g.stroke();
    }
    ["N", "E", "S", "W"].forEach((l, i) => {
      const a = rad(i * 90 - 90);
      this._text(g, l, ctr.x + Math.cos(a) * (R + 11), ctr.y + Math.sin(a) * (R + 11) + 4, ring, 13, "center", true);
    });

    // Beam.
    const period = (this._config.sweep_period || 4) * 1000;
    const beam = this._sweepOn ? ((performance.now() % period) / period) * 360 : null;
    if (beam != null) {
      const a0 = rad(beam - 90);
      const tail = rad(70);
      if (g.createConicGradient) {
        const grad = g.createConicGradient(a0 - tail, ctr.x, ctr.y);
        grad.addColorStop(0, "rgba(74,222,128,0)");
        grad.addColorStop(tail / (Math.PI * 2), "rgba(74,222,128,0.28)");
        grad.addColorStop(tail / (Math.PI * 2) + 0.0001, "rgba(74,222,128,0)");
        grad.addColorStop(1, "rgba(74,222,128,0)");
        g.fillStyle = grad;
        g.beginPath();
        g.moveTo(ctr.x, ctr.y);
        g.arc(ctr.x, ctr.y, R, a0 - tail, a0);
        g.closePath();
        g.fill();
      }
      g.strokeStyle = "rgba(134,239,172,0.9)";
      g.lineWidth = 1.5;
      g.beginPath();
      g.moveTo(ctr.x, ctr.y);
      g.lineTo(ctr.x + Math.cos(a0) * R, ctr.y + Math.sin(a0) * R);
      g.stroke();
    }

    // Home: "+".
    g.strokeStyle = sat ? "#ffffff" : "#0f172a";
    g.lineWidth = 2;
    g.beginPath();
    g.moveTo(ctr.x - 7, ctr.y);
    g.lineTo(ctr.x + 7, ctr.y);
    g.moveTo(ctr.x, ctr.y - 7);
    g.lineTo(ctr.x, ctr.y + 7);
    g.stroke();

    // Aircraft.
    const now = Date.now();
    const blink = Math.floor(now / 400) % 2 === 0;
    const items = this._aircraft
      .map((a) => {
        const pos = this._position(a, now);
        return { a, pos, d: distanceKm(c.lat, c.lon, pos[0], pos[1]), b: bearingDeg(c.lat, c.lon, pos[0], pos[1]) };
      })
      .sort((x, y) => y.d - x.d);
    const labelled = new Set(
      [...items]
        .sort((x, y) => x.d - y.d)
        .slice(0, this._config.labels)
        .map((x) => x.a.hex),
    );
    if (this._selected) labelled.add(this._selected);

    for (const { a, pos, b } of items) {
      const p = map.latLngToContainerPoint(pos);
      if (p.x < -40 || p.y < -40 || p.x > w + 40 || p.y > h + 40) continue;
      const em = isEmergency(a);
      const col = em ? EMERGENCY : KINDS[a.kind].color;

      // Trail dots.
      const tr = this._trails.get(a.hex) || [];
      for (let i = 0; i < tr.length; i++) {
        const q = map.latLngToContainerPoint(tr[i]);
        g.globalAlpha = 0.15 + (0.55 * (i + 1)) / tr.length;
        g.fillStyle = col;
        g.beginPath();
        g.arc(q.x, q.y, 1.6, 0, Math.PI * 2);
        g.fill();
      }
      g.globalAlpha = 1;

      // Blip: flares up when the beam passes, then fades over ~1.5 s.
      if (beam != null) {
        const since = (((beam - b) % 360) + 360) % 360;
        const sec = (since / 360) * (period / 1000);
        const k = Math.exp(-sec / 0.6);
        if (k > 0.03) {
          const rr = 8 + 10 * k;
          const gr = g.createRadialGradient(p.x, p.y, 0, p.x, p.y, rr);
          gr.addColorStop(0, this._alpha(col, 0.75 * k));
          gr.addColorStop(1, this._alpha(col, 0));
          g.fillStyle = gr;
          g.beginPath();
          g.arc(p.x, p.y, rr, 0, Math.PI * 2);
          g.fill();
        }
      }

      if (em && !blink) {
        // Blink off-phase: only a red ring.
        g.strokeStyle = EMERGENCY;
        g.lineWidth = 2;
        g.beginPath();
        g.arc(p.x, p.y, 12, 0, Math.PI * 2);
        g.stroke();
      } else {
        this._icon(g, a, p.x, p.y, col);
      }

      if (a.hex === this._selected) {
        g.strokeStyle = "#ffffff";
        g.lineWidth = 1.5;
        g.strokeRect(p.x - 14, p.y - 14, 28, 28);
        // Heading vector: where it will be in 2 minutes.
        if (a.gs && a.track != null && !a.ground) {
          const ahead = destination(pos[0], pos[1], a.track, (a.gs * NM_KM * 120) / 3600);
          const q = map.latLngToContainerPoint(ahead);
          g.setLineDash([3, 4]);
          g.strokeStyle = col;
          g.beginPath();
          g.moveTo(p.x, p.y);
          g.lineTo(q.x, q.y);
          g.stroke();
          g.setLineDash([]);
        }
      }

      if (labelled.has(a.hex)) {
        const cs = a.callsign || a.reg || a.hex.toUpperCase();
        const arrow = a.vs == null || Math.abs(a.vs) < 300 ? "" : a.vs > 0 ? "↑" : "↓";
        this._text(g, cs, p.x + 13, p.y - 2, col, 12, "left", true);
        this._text(g, `${fmtAltShort(a)}${arrow}`, p.x + 13, p.y + 11, "#cbd5e1", 11, "left");
      }
    }
    void kmPx;
  }

  _alpha(hex, a) {
    const n = parseInt(hex.slice(1), 16);
    return `rgba(${(n >> 16) & 255},${(n >> 8) & 255},${n & 255},${a})`;
  }

  _text(g, s, x, y, color, size, align, bold) {
    g.font = `${bold ? "700 " : ""}${size}px "Roboto Condensed", Roboto, "Segoe UI", sans-serif`;
    g.textAlign = align;
    g.lineWidth = 3;
    g.strokeStyle = this._style === "light" || this._style === "osm" ? "rgba(255,255,255,0.9)" : "rgba(5,8,12,0.9)";
    g.strokeText(s, x, y);
    g.fillStyle = this._style === "light" || this._style === "osm" ? this._darken(color) : color;
    g.fillText(s, x, y);
  }

  _darken(hex) {
    if (!hex.startsWith("#")) return hex;
    const n = parseInt(hex.slice(1), 16);
    const f = 0.6;
    return `rgb(${Math.round(((n >> 16) & 255) * f)},${Math.round(((n >> 8) & 255) * f)},${Math.round((n & 255) * f)})`;
  }

  // Icons drawn in a 24x24 box pointing north, then rotated to the track (like the TFT).
  _icon(g, a, x, y, col) {
    g.save();
    g.translate(x, y);
    if (a.track != null && a.kind !== "BALLOON" && a.kind !== "PARA") g.rotate(rad(a.track));
    g.fillStyle = col;
    g.strokeStyle = "rgba(5,8,12,0.85)";
    g.lineWidth = 1.2;
    g.lineJoin = "round";
    const P = (pts) => {
      g.beginPath();
      g.moveTo(pts[0], pts[1]);
      for (let i = 2; i < pts.length; i += 2) g.lineTo(pts[i], pts[i + 1]);
      g.closePath();
      g.fill();
      g.stroke();
    };
    switch (a.kind) {
      case "AIRLINE":
      case "MILITARY":
        // Swept-wing jet.
        P([0, -11, 1.8, -7, 1.8, -2, 10, 3, 10, 5, 1.8, 2.5, 1.5, 7, 4.5, 9.5, 4.5, 11, 0, 10, -4.5, 11, -4.5, 9.5, -1.5, 7, -1.8, 2.5, -10, 5, -10, 3, -1.8, -2, -1.8, -7]);
        break;
      case "HELI":
        P([0, -6, 3, -3, 3, 3, 0.8, 5, 0.8, 11, 3, 12, -3, 12, -0.8, 11, -0.8, 5, -3, 3, -3, -3]);
        g.strokeStyle = col;
        g.lineWidth = 1.6;
        g.beginPath();
        g.moveTo(-9, -9);
        g.lineTo(9, 9);
        g.moveTo(9, -9);
        g.lineTo(-9, 9);
        g.stroke();
        break;
      case "GLIDER":
        P([0, -8, 1, -4, 1, -1.5, 13, -0.5, 13, 1, 1, 1.2, 0.8, 8, 3.5, 9, 3.5, 10.5, -3.5, 10.5, -3.5, 9, -0.8, 8, -1, 1.2, -13, 1, -13, -0.5, -1, -1.5, -1, -4]);
        break;
      case "PARA":
        g.beginPath();
        g.arc(0, 2, 9, Math.PI * 1.1, Math.PI * 1.9);
        g.lineWidth = 3.5;
        g.strokeStyle = col;
        g.stroke();
        g.lineWidth = 1;
        g.beginPath();
        g.moveTo(-7, -1);
        g.lineTo(0, 7);
        g.lineTo(7, -1);
        g.stroke();
        g.beginPath();
        g.arc(0, 7, 2, 0, Math.PI * 2);
        g.fill();
        break;
      case "BALLOON":
        g.beginPath();
        g.arc(0, -3, 7, 0, Math.PI * 2);
        g.fill();
        g.stroke();
        g.fillRect(-2, 6, 4, 3);
        break;
      case "DRONE":
        g.strokeStyle = col;
        g.lineWidth = 2;
        g.beginPath();
        g.moveTo(-6, -6);
        g.lineTo(6, 6);
        g.moveTo(6, -6);
        g.lineTo(-6, 6);
        g.stroke();
        for (const [dx, dy] of [[-6, -6], [6, -6], [-6, 6], [6, 6]]) {
          g.beginPath();
          g.arc(dx, dy, 3, 0, Math.PI * 2);
          g.stroke();
        }
        break;
      default:
        // GA: straight wing, small tail.
        P([0, -10, 1.5, -7, 1.5, -3, 11, -2, 11, 1, 1.5, 1, 1, 7, 4.5, 8, 4.5, 10, 0, 9.5, -4.5, 10, -4.5, 8, -1, 7, -1.5, 1, -11, 1, -11, -2, -1.5, -3, -1.5, -7]);
    }
    g.restore();
  }
}

const CSS = `
  :host { display: block; }
  ha-card { overflow: hidden; background: #05080c; border: 1px solid #0e141b; }
  .wrap { position: relative; height: var(--srm-height, 600px); background: #05080c; font-family: "Roboto Condensed", Roboto, "Segoe UI", sans-serif; }
  .map { position: absolute; inset: 0; background: #05080c; }
  .wrap[data-style="light"] .map, .wrap[data-style="osm"] .map { background: #e5e7eb; }
  .overlay { position: absolute; inset: 0; pointer-events: none; z-index: 450; }
  .leaflet-control-attribution { background: rgba(5,8,12,0.6) !important; color: #94a3b8 !important; font-size: 10px; }
  .leaflet-control-attribution a { color: #cbd5e1 !important; }
  .leaflet-bar a { background: #0e141bdd; color: #e2e8f0; border-bottom-color: #1e293b; }
  .leaflet-bar a:hover { background: #1e293b; color: #fff; }
  .leaflet-bar { border: 1px solid #1e293b !important; }
  .hud { position: absolute; z-index: 500; color: #e2e8f0; }
  .top-left { top: 10px; left: 10px; background: #0e141bd9; border: 1px solid #1e293b; border-radius: 10px; padding: 6px 10px; backdrop-filter: blur(4px); }
  .title { display: flex; align-items: center; gap: 8px; font-weight: 700; letter-spacing: 1px; font-size: 14px; }
  .rng { color: #4ade80; font-weight: 700; }
  .counts { font-size: 12px; color: #94a3b8; margin-top: 2px; }
  .counts b { color: #e2e8f0; font-size: 14px; }
  .dot { width: 9px; height: 9px; border-radius: 50%; background: #64748b; display: inline-block; }
  .dot.ok { background: #4ade80; box-shadow: 0 0 6px #4ade80; }
  .dot.warn { background: #facc15; }
  .dot.bad { background: #ef4444; }
  .top-right { top: 10px; right: 10px; display: flex; gap: 6px; }
  .btn { background: #0e141bd9; color: #e2e8f0; border: 1px solid #1e293b; border-radius: 8px; padding: 5px 10px; font: inherit; font-size: 13px; cursor: pointer; min-width: 34px; }
  .btn:hover { background: #1e293b; }
  .btn.off { color: #64748b; }
  .banner { position: absolute; z-index: 510; top: 52px; left: 50%; transform: translateX(-50%); padding: 4px 14px; border-radius: 6px; font-weight: 700; font-size: 13px; max-width: 80%; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .banner.warn { background: #f59e0b; color: #05080c; }
  .banner.crit { background: #ef4444; color: #fff; animation: blink 0.8s steps(2) infinite; }
  @keyframes blink { 50% { opacity: 0.55; } }
  .legend { position: absolute; z-index: 500; left: 10px; bottom: 18px; display: flex; flex-wrap: wrap; gap: 4px 10px; background: #0e141bd9; border: 1px solid #1e293b; border-radius: 8px; padding: 4px 8px; font-size: 11px; color: #cbd5e1; max-width: calc(100% - 80px); }
  .legend i { display: inline-block; width: 8px; height: 8px; border-radius: 2px; margin-right: 4px; }
  .panel { position: absolute; z-index: 520; right: 10px; top: 52px; width: 300px; max-width: calc(100% - 20px); background: #0e141bf0; border: 1px solid #1e293b; border-left: 4px solid var(--k); border-radius: 10px; padding: 10px 12px; color: #e2e8f0; box-shadow: 0 8px 24px rgba(0,0,0,.5); }
  .panel .close { position: absolute; right: 6px; top: 4px; background: none; border: 0; color: #94a3b8; font-size: 20px; cursor: pointer; }
  .p-head { display: flex; align-items: baseline; gap: 8px; }
  .cs { font-size: 22px; font-weight: 700; color: var(--k); }
  .kind { font-size: 12px; color: #94a3b8; text-transform: uppercase; }
  .src { font-size: 10px; border: 1px solid #334155; border-radius: 4px; padding: 0 4px; color: #94a3b8; }
  .p-sub { font-size: 12px; color: #cbd5e1; margin: 2px 0 4px; }
  .p-route { font-size: 13px; margin-bottom: 6px; min-height: 4px; }
  .muted { color: #94a3b8; }
  .grid { display: grid; grid-template-columns: 1fr 1fr; gap: 6px 12px; }
  .grid label { display: block; font-size: 10px; color: #64748b; text-transform: uppercase; letter-spacing: .5px; }
  .grid b { font-size: 14px; }
  .grid small { margin-left: 6px; color: #94a3b8; font-size: 11px; }
  .up { color: #4ade80; } .dn { color: #f59e0b; }
  .sq-em { color: #ef4444; }
  .links { margin-top: 8px; display: flex; gap: 12px; font-size: 12px; }
  .links a { color: #22d3ee; text-decoration: none; }
  .err { position: absolute; z-index: 600; inset: auto 10px 50% 10px; text-align: center; color: #fca5a5; background: #0e141bf0; padding: 10px; border-radius: 8px; }
  @media (max-width: 600px) {
    .panel { top: auto; bottom: 10px; right: 10px; left: 10px; width: auto; }
    .legend { display: none; }
  }
`;

customElements.define("sky-radar-map-card", SkyRadarMapCard);
window.customCards = window.customCards || [];
window.customCards.push({
  type: "sky-radar-map-card",
  name: "Sky Radar — mapa",
  description: "Mapa z radarem Sky Radar: samoloty z ADS-B (adsb.lol), wiązka, ślady, szczegóły lotu.",
  preview: false,
});
console.info(`%c SKY-RADAR-MAP-CARD %c ${CARD_VERSION} `, "background:#05080c;color:#4ade80", "background:#4ade80;color:#05080c");
