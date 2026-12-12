# Sky Radar — ESPHome

Mały radar lotniczy na ESP32 z 2,8" ekranem dotykowym: pokazuje samoloty, śmigłowce, szybowce i paralotnie w okolicy,
kierunek ich lotu, starty i lądowania na wybranym lotnisku, pogodę (METAR), częstotliwości radiowe oraz alerty:
zamknięcie lotniska lub przestrzeni (NOTAM), squawk 7700/7600/7500, lotnictwo wojskowe, awarie źródeł danych.
Wszystko widać też w Home Assistant, skąd można urządzeniem sterować — łącznie ze zmianą lokalizacji i lotniska.

Domyślnie skonfigurowany dla okolic Rzeszowa (Niechobrz, lotnisko Rzeszów-Jasionka EPRZ).

## Sprzęt

| Element | Model |
|---|---|
| Mikrokontroler | ESP32-32U (ESP32-WROOM-32U, złącze anteny U.FL) — dowolna płytka ESP32 DevKit |
| Ekran | 2,8" TFT SPI 240×320, ILI9341, z dotykiem rezystancyjnym XPT2046 (czerwona płytka „v1.2”, panel np. HSD028309) |
| Opcjonalnie | pasywny brzęczyk na GPIO26 (alarmy krytyczne) |

Bez przycisków — całą obsługę zapewnia dotyk.

## Podłączenie

![Schemat podłączenia](docs/wiring.svg)

| Pin ekranu | ESP32 | Uwagi |
|---|---|---|
| VCC | 3V3 | lub 5V (zworka J1 otwarta, tak jest fabrycznie) |
| GND | GND | |
| CS | GPIO5 | CS ekranu |
| RESET | GPIO17 | |
| DC | GPIO16 | |
| SDI (MOSI) | GPIO23 | wspólne z T_DIN |
| SCK | GPIO18 | wspólne z T_CLK |
| LED | GPIO21 | podświetlenie (PWM) |
| SDO (MISO) | GPIO19 | wspólne z T_DO |
| T_CLK | GPIO18 | |
| T_CS | GPIO14 | CS dotyku |
| T_DIN | GPIO23 | |
| T_DO | GPIO19 | |
| T_IRQ | GPIO27 | przerwanie dotyku |

Więcej: [docs/wiring.md](docs/wiring.md).

## Ekrany i gesty

Pięć ekranów: **Radar**, **Lista**, **Szczegóły**, **Lotnisko**, **Alerty**. Projekt interfejsu:
[docs/ui-design.md](docs/ui-design.md).

| Gest | Działanie |
|---|---|
| przesunięcie w lewo / w prawo | następny / poprzedni ekran |
| przytrzymanie (0,8 s) | jasność podświetlenia: 100 → 60 → 25 → 5 % |
| stuknięcie w środek paska stanu | zasięg 10 / 25 / 50 / 100 km |
| stuknięcie w ikonę alertu lub baner | ekran Alerty |
| **Radar:** stuknięcie w samolot | wybór; stuknięcie w panel na dole → Szczegóły |
| **Radar:** w górę / w dół | przybliż / oddal |
| **Lista:** stuknięcie w wiersz | Szczegóły tego lotu; w górę/dół — przewijanie |
| **Szczegóły:** stuknięcie, w górę / w dół | następny / poprzedni lot |
| **Lotnisko:** stuknięcie | odśwież METAR i NOTAM |
| **Alerty:** stuknięcie | potwierdź (wycisz) alerty; w górę/dół — przewijanie |

Kolory: rejsowe — cyjan, GA — zielony, śmigłowce — fiolet, szybowce — żółty, paralotnie/balony — pomarańcz,
wojsko — pomarańczowo-czerwony, emergency — czerwony (miga).

## Źródła danych

| Dane | Źródło | Klucz |
|---|---|---|
| Samoloty (ADS-B, MLAT) | [adsb.lol](https://adsb.lol) `api.adsb.lol/v2/point` | nie |
| Szybowce, paralotnie, małe GA (FLARM) | [Open Glider Network](https://www.glidernet.org), strumień APRS | nie |
| Trasy lotów | [adsbdb.com](https://www.adsbdb.com) | nie |
| METAR i dane lotnisk | [aviationweather.gov](https://aviationweather.gov/data/api/) | nie |
| NOTAM | [ICAO API Data Service](https://applications.icao.int/dataservices/) lub własny URL | **tak** |

OGN respektuje flagi „no tracking” i „stealth”. Starty i lądowania są wykrywane z ADS-B (faza lotu względem osi pasa),
nie z rozkładu.

### NOTAM

Darmowe, otwarte źródło NOTAM bez klucza nie istnieje. Domyślnie używany jest ICAO API Data Service — załóż konto,
weź klucz i wpisz go w `icao_api_key`. Ścieżkę zapytania możesz zmienić (`notam: url:`), jeśli ICAO ją zmieni lub masz
własne źródło zwracające ten sam format JSON (pola `id`, `location`, `Qcode`, `message`, `all`, `startdate`, `enddate`).
Placeholdery: `{api_key}`, `{locations}` (obserwowane lotnisko + `locations`, domyślnie `EPWW`), `{icao}`.
Bez klucza NOTAM-y są wyłączone, reszta działa.

## Instalacja

1. W ESPHome Device Builder (Home Assistant) utwórz urządzenie i wklej [example-device.yaml](example-device.yaml).
2. Do `secrets.yaml` dodaj `wifi_ssid`, `wifi_password`, `sky_radar_api_key` (klucz szyfrowania API) i opcjonalnie
   `icao_api_key` (albo wpisz `""`).
3. Ustaw swoje `latitude` / `longitude`, wgraj przez USB, potem przez OTA.
4. Skalibruj dotyk: [docs/touch-calibration.md](docs/touch-calibration.md).

Kompilacja z wiersza poleceń (w tym repozytorium):

```sh
docker run --rm -v "$PWD:/config" ghcr.io/esphome/esphome:stable compile ci-test.yaml
```

## Home Assistant

Urządzenie łączy się natywnym API ESPHome. Encje (nazwy po polsku):

- **Czujniki:** samoloty w zasięgu, loty rejsowe / GA i śmigłowce / szybowce i paralotnie / wojskowe, najbliższy
  samolot (odległość, wysokość), lądowania i starty dziś, aktywne NOTAM-y, alerty, WiFi.
- **Tekstowe:** najbliższy lot, wybrany lot, status lotniska, nazwa lotniska, pas w użyciu, ostatni start/lądowanie,
  METAR, wiatr, częstotliwości radiowe, alert.
- **Binarne:** lotnisko zamknięte, emergency w zasięgu, wojsko w zasięgu, dane ADS-B, połączenie OGN.
- **Sterowanie:** ekran (select), zasięg, szerokość i długość geograficzna, lotnisko ICAO (pole tekstowe),
  automatyczne przełączanie ekranów, brzęczyk, podświetlenie (light), przyciski: odśwież, następny samolot,
  potwierdź alerty, lokalizacja z Home Assistant, przywróć ustawienia z YAML, restart.
- **Akcje:** `esphome.sky_radar_set_alert` (title, message, severity: info/warning/critical, minutes),
  `esphome.sky_radar_clear_alert`, `esphome.sky_radar_show_screen` (screen),
  `esphome.sky_radar_set_location` (latitude, longitude), `esphome.sky_radar_set_airport` (icao).
- **Zdarzenia:** `esphome.sky_radar_alert` (severity, title, text, key) i `esphome.sky_radar_movement`
  (type: landing/takeoff/go_around, callsign, runway, other).

### Przeprowadzka — zmiana lokalizacji i lotniska

Nie trzeba niczego przekompilowywać. W Home Assistant:

- wpisz nowe współrzędne (encje *Szerokość/Długość geograficzna*) albo naciśnij **Lokalizacja z Home Assistant**
  (bierze współrzędne strefy `zone.home`),
- w polu **Lotnisko ICAO** wpisz kod, np. `EPKK` dla Krakowa — urządzenie samo pobierze nazwę, wysokość, pasy
  i częstotliwości z aviationweather.gov.

Ustawienia są zapisywane w pamięci flash i przetrwają restart. **Przywróć ustawienia z YAML** wraca do konfiguracji.
Dla lotniska z YAML używane są dokładne progi pasa; dla lotnisk pobranych automatycznie progi są wyznaczane z punktu
odniesienia lotniska i kursu pasa (`magnetic_declination`, domyślnie 6° dla Polski) — to wystarcza do wykrywania
podejść, startów i lądowań. Najdokładniej: wpisz progi swojego lotniska w YAML (`airport: runways:`).

Przykład automatyzacji:

```yaml
automation:
  - alias: Sky Radar — alert krytyczny
    triggers:
      - trigger: event
        event_type: esphome.sky_radar_alert
        event_data:
          severity: critical
    actions:
      - action: notify.mobile_app_telefon
        data:
          title: "{{ trigger.event.data.title }}"
          message: "{{ trigger.event.data.text }}"
```

## Częstotliwości radiowe

Ekran *Lotnisko* i encja *Częstotliwości radiowe* pokazują częstotliwości obserwowanego lotniska. Dla EPRZ domyślnie:
TWR 126,805, ATIS 124,955, DEL 121,805 MHz oraz awaryjna 121,500 — według źródeł wtórnych, **sprawdź je w aktualnym
AIP Polska (AD 2.18 EPRZ)**. Możesz je nadpisać w YAML (`airport: frequencies:`).

Lotnicze pasmo VHF to 118–137 MHz, modulacja **AM**. ESP32 nie odbierze go sam; potrzebny jest odbiornik z AM na
paśmie lotniczym: skaner, ręczny odbiornik lotniczy albo tani odbiornik SDR (RTL-SDR) z anteną — np. na Raspberry Pi
z `rtl_airband`, który może streamować dźwięk do sieci domowej. Samoloty w powietrzu słychać z dużych odległości,
naziemną wieżę zwykle w promieniu kilkudziesięciu km (zależnie od terenu i anteny).

Kwestie prawne (w skrócie, to nie porada prawna): posiadanie odbiornika jest w Polsce legalne, ale przepisy
o tajemnicy komunikacji zabraniają utrwalania, rozpowszechniania i wykorzystywania treści korespondencji radiowej,
która nie jest skierowana do Ciebie. Nadawanie na tych częstotliwościach wymaga uprawnień.

## Rozwój

- `components/sky_radar/` — komponent ESPHome (C++ i `__init__.py`); logika jest niezależna od ESPHome
  (parsery, model ruchu, alerty, gesty) i ma testy na PC.
- `tests/` — testy jednostkowe: `make -C tests` (g++, ASan/UBSan; pobiera ArduinoJson).
- `sky-radar.yaml` — pakiet konfiguracji, `ci-test.yaml` — konfiguracja do kompilacji w CI.

## Licencja

MIT. Dane: adsb.lol (ODbL), OGN (zasady OGN — szanuj prywatność pilotów), aviationweather.gov (domena publiczna).
Urządzenie służy do celów hobbystycznych i **nie może być używane do nawigacji ani decyzji operacyjnych**.
