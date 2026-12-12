# Sky Radar dla ESPHome

[![CI](https://github.com/mryndak/esphome-sky-radar/actions/workflows/ci.yml/badge.svg)](https://github.com/mryndak/esphome-sky-radar/actions/workflows/ci.yml)
[![ESPHome](https://img.shields.io/badge/ESPHome-%E2%89%A52026.11-000?logo=esphome)](https://esphome.io)
[![Home Assistant](https://img.shields.io/badge/Home%20Assistant-ESPHome%20API-41BDF5?logo=homeassistant&logoColor=white)](https://www.home-assistant.io/integrations/esphome/)
[![Licencja: MIT](https://img.shields.io/badge/licencja-MIT-green.svg)](LICENSE)

Komponent ESPHome i gotowa konfiguracja, które z ESP32 i taniego ekranu dotykowego 2,8" robią **radar ruchu
lotniczego w okolicy**: samoloty, śmigłowce, szybowce i paralotnie w zasięgu, starty i lądowania na wybranym lotnisku,
pogoda (METAR), strefy PAŻP, NOTAM-y i alerty. Wszystko jest dostępne w Home Assistant jako encje, akcje i zdarzenia,
a lokalizację i lotnisko zmienisz z HA bez ponownej kompilacji.

> [!WARNING]
> Projekt hobbystyczny. Dane pochodzą z serwisów społecznościowych i mogą być niepełne lub opóźnione —
> **nie używaj go do nawigacji ani decyzji operacyjnych**.

![Widok Radar w Home Assistant](home-assistant/radar-view.jpg)

## Spis treści

- [Funkcje](#funkcje)
- [Wymagania](#wymagania)
- [Podłączenie](#podłączenie)
- [Instalacja](#instalacja)
- [Konfiguracja](#konfiguracja)
- [Home Assistant](#home-assistant)
- [Obsługa dotykiem](#obsługa-dotykiem)
- [Źródła danych](#źródła-danych)
- [Rozwiązywanie problemów](#rozwiązywanie-problemów)
- [Rozwój](#rozwój)
- [Licencja](#licencja)

## Funkcje

- **Radar** z obracającą się wiązką, okręgami odległości (domyślnie 10/20/30/40 km) i kolorami według typu lotu:
  rejsowe, GA, śmigłowce, szybowce, paralotnie/balony, wojsko, emergency (miga).
- **Lista lotów** i **szczegóły** wybranego lotu: typ, rejestracja, trasa, wysokość, prędkość, kurs, squawk.
- **Lotnisko**: METAR, wiatr, pas w użyciu, starty i lądowania wykrywane z ADS-B, częstotliwości radiowe.
- **Strefy PAŻP** (TRA/TSA/D/R/ADHOC) z aktualnego planu użycia przestrzeni — bez klucza.
- **NOTAM-y** (ICAO API, opcjonalnie) z oszczędnym harmonogramem zapytań.
- **Alerty**: zamknięcie lotniska, squawk 7500/7600/7700, wojsko w pobliżu, aktywna strefa nad domem, awaria źródła
  danych; opcjonalny brzęczyk.
- **Home Assistant**: ponad 40 encji, 5 akcji, 2 zdarzenia i karta mapy z radarem do dashboardu.
- **Bez przycisków** — obsługa gestami na ekranie dotykowym.

## Wymagania

| Element | Wymaganie |
|---|---|
| Mikrokontroler | ESP32 (testowane: ESP32-32U / WROOM-32U, dowolna płytka DevKit) |
| Ekran | 2,8" TFT SPI 240×320, **ILI9341** z dotykiem rezystancyjnym **XPT2046** (czerwona płytka „v1.2”, panel np. HSD028309) |
| Opcjonalnie | pasywny brzęczyk na GPIO26 |
| Oprogramowanie | ESPHome **2026.11** lub nowszy (framework ESP-IDF), Home Assistant z integracją ESPHome |
| Sieć | WiFi z dostępem do internetu (HTTPS oraz APRS na porcie 14580) |

## Podłączenie

![Schemat podłączenia](docs/wiring.svg)

Ekran i dotyk mają **osobne magistrale SPI** — żaden pin ESP32 nie ma dwóch przewodów.

| Pin modułu | ESP32 | Uwagi |
|---|---|---|
| VCC | 3V3 | lub 5V, gdy zworka J1 jest otwarta (fabrycznie) |
| GND | GND | |
| CS | GPIO5 | |
| RESET | GPIO17 | |
| DC | GPIO16 | |
| SDI (MOSI) | GPIO23 | |
| SCK | GPIO18 | |
| LED | GPIO21 | podświetlenie (PWM) |
| SDO (MISO) | — | **nie podłączaj** — na części modułów blokuje linię |
| T_CLK | GPIO25 | |
| T_CS | GPIO14 | |
| T_DIN | GPIO33 | |
| T_DO | GPIO32 | |
| T_IRQ | GPIO27 | |

Szczegóły i kolory przewodów: [docs/wiring.md](docs/wiring.md).

## Instalacja

1. W **ESPHome Device Builder** utwórz nowe urządzenie i zastąp jego YAML zawartością
   [example-device.yaml](example-device.yaml):

   ```yaml
   substitutions:
     name: sky-radar
     friendly_name: Sky Radar
     latitude: "49.9823"   # Twoja pozycja (później zmienisz ją z HA)
     longitude: "21.8690"
     range_km: "40"

   external_components:
     - source: github://mryndak/esphome-sky-radar@main
       components: [sky_radar]

   packages:
     sky_radar: github://mryndak/esphome-sky-radar/sky-radar.yaml@main

   wifi:
     ssid: !secret wifi_ssid
     password: !secret wifi_password

   api:
     encryption:
       key: !secret sky_radar_api_key
   ```

2. W `secrets.yaml` dodaj `wifi_ssid`, `wifi_password` i `sky_radar_api_key`
   (losowy klucz wygenerujesz na [esphome.io](https://esphome.io/components/api.html#configuration-variables)).
3. Pierwszy raz wgraj przez USB, kolejne aktualizacje przez OTA.
4. Home Assistant wykryje urządzenie (*Ustawienia → Urządzenia i usługi*). Kliknij **Konfiguruj** i podaj klucz
   szyfrowania z `secrets.yaml`.
5. Jeśli dotyk trafia obok, skalibruj go: [docs/touch-calibration.md](docs/touch-calibration.md).

Opcjonalnie dodaj do dashboardu **kartę mapy z radarem**: [home-assistant/README.md](home-assistant/README.md).

## Konfiguracja

### Substytucje pakietu

Najczęstsze ustawienia zmieniasz w `substitutions:` pliku urządzenia, bez edycji pakietu.

| Substytucja | Domyślnie | Opis |
|---|---|---|
| `name` / `friendly_name` | `sky-radar` / `Sky Radar` | nazwa urządzenia w ESPHome i HA |
| `latitude`, `longitude` | Niechobrz | środek radaru (później z HA) |
| `range_km` | `40` | zasięg radaru w km |
| `timezone` | `Europe/Warsaw` | strefa czasowa (statystyki „dziś”) |
| `icao_api_key` | `""` | klucz ICAO API do NOTAM-ów (wygodniej wpisać w HA) |
| `touch_x_min`, `touch_x_max`, `touch_y_min`, `touch_y_max` | `280`, `3860`, `340`, `3860` | kalibracja dotyku (surowe wartości XPT2046) |
| `touch_threshold` | `150` | minimalny nacisk; mniej = czulej |
| `touch_swap_xy`, `touch_mirror_x`, `touch_mirror_y` | `false` | orientacja dotyku |
| `touch_clk_pin`, `touch_mosi_pin`, `touch_miso_pin` | `GPIO25`, `GPIO33`, `GPIO32` | piny magistrali SPI dotyku |

### Komponent `sky_radar`

Pakiet konfiguruje komponent za Ciebie. Opcje możesz nadpisać blokiem `sky_radar:` w pliku urządzenia — ESPHome
scali go z pakietem:

```yaml
sky_radar:
  notam:
    interval: 24h
  sweep:
    period: 8s
```

**Opcje główne**

- **latitude**, **longitude** (*Wymagane*, liczba): środek radaru.
- **range** (*Opcjonalne*, km, 2–250): zasięg. Domyślnie `40`.
- **time_id**, **font_small**, **font_medium**, **font_large**, **font_xlarge** (*Wymagane*, ID): zegar i czcionki
  (ustawione w pakiecie).
- **display_id**, **touchscreen_id**, **backlight_id** (*Opcjonalne*, ID): ekran, dotyk, podświetlenie.

**sweep** — animacja wiązki

- **enabled** (*Opcjonalne*, bool): domyślnie `true`; można też przełączać z HA.
- **period** (*Opcjonalne*, czas, min. 1 s): pełny obrót. Domyślnie `6s`.
- **frame_interval** (*Opcjonalne*, czas, min. 50 ms): odstęp klatek. Domyślnie `100ms`.

**adsb** — samoloty (adsb.lol)

- **enabled** (domyślnie `true`), **url**, **interval** (domyślnie `10s`, min. `5s`).

**ogn** — szybowce i paralotnie (Open Glider Network, APRS)

- **enabled** (domyślnie `true`), **host** (domyślnie `aprs.glidernet.org`), **port** (domyślnie `14580`).

**metar** — pogoda (aviationweather.gov)

- **enabled** (domyślnie `true`), **url**, **interval** (domyślnie `10min`).

**airspace** — strefy PAŻP (tylko Polska)

- **enabled** (domyślnie `true`), **url**, **interval** (domyślnie `10min`, min. `2min`).

**notam** — NOTAM-y (ICAO API)

- **api_key** (*Opcjonalne*, tekst): klucz; bez klucza NOTAM-y są wyłączone.
- **url** (*Opcjonalne*): szablon zapytania z polami `{api_key}`, `{locations}`, `{icao}`.
- **locations** (*Opcjonalne*): dodatkowe kody ICAO poza lotniskiem. Domyślnie `EPWW` (FIR Warszawa).
- **interval** (*Opcjonalne*, czas, min. 30 min): domyślnie `12h` — zobacz [limit zapytań](#notam).
- **enabled** (*Opcjonalne*, bool): wymusza włączenie lub wyłączenie.

**routes** — trasy lotów (adsbdb.com)

- **enabled** (domyślnie `true`), **url**.

**airport** — obserwowane lotnisko (domyślnie Rzeszów-Jasionka)

- **icao** (domyślnie `EPRZ`), **iata** (`RZE`), **name**, **elevation** (w stopach, `675`).
- **runways** (lista 1–4): `end_a` i `end_b` z `name`, `latitude`, `longitude` progów pasa.
- **frequencies** (lista do 6): `name` i `mhz`, np. `{name: TWR, mhz: "126.805"}`.
- **magnetic_declination** (stopnie, domyślnie `6.0`): do wyznaczania progów lotnisk pobranych automatycznie.

**alerts**

- **military_info** (domyślnie `true`): informacja o lotnictwie wojskowym w zasięgu.
- **air_defence_warning** (domyślnie `true`): ostrzeżenie o typach związanych z obroną powietrzną.

**Wyzwalacze**

- **on_alert**: nowy alert; zmienne `severity`, `title`, `text`, `key`.
- **on_movement**: start, lądowanie albo odejście na drugi krąg; zmienne `type`, `callsign`, `runway`, `other`.

## Home Assistant

Urządzenie łączy się przez natywne API ESPHome. Nazwy encji są po polsku.

### Encje

| Platforma | Encje |
|---|---|
| `sensor` | Samoloty w zasięgu · Loty rejsowe · Loty GA i śmigłowce · Szybowce i paralotnie · Loty wojskowe · Najbliższy samolot odległość · Najbliższy samolot wysokość · Lądowania dziś · Starty dziś · Aktywne NOTAM-y · Aktywne strefy w pobliżu · Alerty · WiFi sygnał |
| `text_sensor` | Najbliższy lot · Wybrany lot · Status lotniska · Nazwa lotniska · Pas w użyciu · Ostatni start lub lądowanie · METAR · Wiatr · Częstotliwości radiowe · Strefy aktywne · Alert |
| `binary_sensor` | Lotnisko zamknięte · Emergency w zasięgu · Wojsko w zasięgu · Dane ADS-B · Połączenie OGN |
| `select` | Ekran (Radar, Lista, Szczegóły, Lotnisko, Alerty) |
| `number` | Zasięg · Szerokość geograficzna · Długość geograficzna |
| `text` | Lotnisko ICAO · Klucz ICAO API (NOTAM) — pole hasła, do HA wraca tylko maska |
| `switch` | Animacja radaru · Automatyczne przełączanie ekranów · Brzęczyk alarmów |
| `light` | Podświetlenie |
| `button` | Odśwież dane · Następny samolot · Potwierdź alerty · Lokalizacja z Home Assistant · Przywróć ustawienia z YAML · Restart |

Lokalizacja, lotnisko, zasięg i klucz NOTAM ustawione z HA są zapisywane we flash i przetrwają restart.
**Przywróć ustawienia z YAML** wraca do konfiguracji z pliku.

### Akcje

| Akcja | Parametry | Działanie |
|---|---|---|
| `esphome.sky_radar_set_alert` | `title`, `message`, `severity` (`info`/`warning`/`critical`), `minutes` | własny alert na ekranie |
| `esphome.sky_radar_clear_alert` | — | usuwa alert ustawiony z HA |
| `esphome.sky_radar_show_screen` | `screen` (`Radar`, `Lista`, `Szczegóły`, `Lotnisko`, `Alerty`) | przełącza ekran |
| `esphome.sky_radar_set_location` | `latitude`, `longitude` | nowy środek radaru |
| `esphome.sky_radar_set_airport` | `icao` | nowe lotnisko; jego dane są pobierane automatycznie |

### Zdarzenia

| Zdarzenie | Dane |
|---|---|
| `esphome.sky_radar_alert` | `severity`, `title`, `text`, `key` |
| `esphome.sky_radar_movement` | `type` (`landing`/`takeoff`/`go_around`), `callsign`, `runway`, `other` |

### Przykłady

Powiadomienie o alercie krytycznym:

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

Przeprowadzka, np. do Krakowa, bez kompilacji:

```yaml
action: esphome.sky_radar_set_airport
data:
  icao: EPKK
```

Potem naciśnij **Lokalizacja z Home Assistant** (bierze współrzędne `zone.home`) albo wywołaj
`esphome.sky_radar_set_location`. Nazwa, wysokość, pasy i częstotliwości lotniska są pobierane z aviationweather.gov.
Progi pasów nowego lotniska są wyliczane z kursu pasa; najdokładniej jest wpisać je w YAML (`airport: runways:`).

## Obsługa dotykiem

Pięć ekranów: **Radar**, **Lista**, **Szczegóły**, **Lotnisko**, **Alerty** ([projekt UI](docs/ui-design.md)).

| Gest | Działanie |
|---|---|
| przesunięcie w lewo / w prawo | następny / poprzedni ekran |
| przytrzymanie (0,8 s) | jasność: 100 → 60 → 25 → 5 % |
| stuknięcie w środek paska stanu | zasięg 10 → 25 → 40 → 60 → 100 km |
| stuknięcie w ikonę alertu lub baner | ekran Alerty |
| **Radar:** stuknięcie w samolot | wybór; stuknięcie w panel na dole → Szczegóły |
| **Radar:** w górę / w dół | przybliż / oddal |
| **Lista:** stuknięcie w wiersz | szczegóły lotu; w górę / w dół — przewijanie |
| **Szczegóły:** stuknięcie, w górę / w dół | następny / poprzedni lot |
| **Lotnisko:** stuknięcie | odśwież METAR i NOTAM |
| **Alerty:** stuknięcie | potwierdź (wycisz) alerty; w górę / w dół — przewijanie |

## Źródła danych

| Dane | Źródło | Klucz |
|---|---|---|
| Samoloty (ADS-B, MLAT) | [adsb.lol](https://adsb.lol) | nie |
| Szybowce, paralotnie, małe GA (FLARM) | [Open Glider Network](https://www.glidernet.org) (APRS) | nie |
| Trasy lotów | [adsbdb.com](https://www.adsbdb.com) | nie |
| METAR i dane lotnisk | [aviationweather.gov](https://aviationweather.gov/data/api/) | nie |
| Strefy TRA/TSA/D/R/ADHOC | [PAŻP airspace.pansa.pl](https://airspace.pansa.pl) (AUP/UUP) | nie |
| NOTAM | [ICAO API Data Service](https://applications.icao.int/dataservices/) lub własny URL | **tak** |

OGN respektuje flagi „no tracking” i „stealth”. Starty i lądowania są wykrywane z ADS-B (faza lotu względem osi
pasa), a nie z rozkładu.

### Strefy PAŻP

Co 10 minut urządzenie pobiera z publicznej mapy PAŻP plan użycia przestrzeni na dziś: strefy z wysokościami,
godzinami i uwagami (często z numerem NOTAM). Strefy w zasięgu są rysowane na radarze: czerwone R/ADHOC/D,
pomarańczowe TRA/TSA, przerywane, gdy są tylko planowane. Alert pojawia się, gdy aktywna strefa jest nad domem albo
w pobliżu aktywuje się strefa R/ADHOC/D. Źródło obejmuje tylko Polskę i nie zawiera zamknięć lotnisk.

### NOTAM

Darmowego źródła NOTAM bez klucza nie ma. Załóż konto w ICAO API Data Service i wpisz klucz w HA (encja
*Klucz ICAO API (NOTAM)*) albo w `icao_api_key`.

> [!IMPORTANT]
> ICAO daje **łącznie 100 darmowych zapytań na klucz**, kolejne są płatne. Dlatego NOTAM-y są pobierane co 12 h,
> czas ostatniego zapytania jest zapisywany we flash (restart nie zużywa zapytania), a ręczne odświeżenie działa
> najwyżej raz na 30 min. Przy 12 h pula wystarcza na ok. 7 tygodni.

### Częstotliwości radiowe

Dla EPRZ domyślnie: TWR 126,805, ATIS 124,955, DEL 121,805 i awaryjna 121,500 MHz — według źródeł wtórnych,
**sprawdź je w aktualnym AIP Polska (AD 2.18)**. Pasmo lotnicze to 118–137 MHz z modulacją AM. ESP32 go nie
odbierze — potrzebny jest skaner albo RTL-SDR (np. z `rtl_airband`). Posiadanie odbiornika jest legalne, ale nie
wolno utrwalać ani rozpowszechniać korespondencji, która nie jest do Ciebie skierowana.

## Rozwiązywanie problemów

| Objaw | Przyczyna i rozwiązanie |
|---|---|
| Dotyk nie działa, w logach `surowe x=0 y=0` | Kontroler dotyku nie odpowiada. Sprawdź T_CLK→GPIO25, T_DIN→GPIO33, T_DO→GPIO32 i T_CS→GPIO14 (każdy osobno, bez rozgałęzień) oraz czy SDO(MISO) ekranu jest odłączone. |
| Ekran reaguje bez dotykania | Podnieś `touch_threshold`, np. do `250`. |
| Lekkie dotknięcia nie działają | Obniż `touch_threshold`, np. do `100`. |
| Dotyk trafia obok | Skalibruj: [docs/touch-calibration.md](docs/touch-calibration.md). |
| HA zgłasza nieprawidłowy klucz szyfrowania, choć klucz jest dobry | Urządzenie przyjmuje najwyżej 5 połączeń API. Zamknij inne podglądy logów (`esphome logs`) i spróbuj ponownie. |
| Ekran jest ciemny | Zasil moduł z 5V (zworka J1 otwarta) i sprawdź encję *Podświetlenie*. |
| Brak NOTAM-ów | Brak klucza ICAO albo wyczerpana pula 100 zapytań. |
| Aktualizacja OTA się wycofuje | Nie resetuj płytki (np. otwierając port szeregowy) w ciągu minuty po OTA — nowa wersja musi się najpierw potwierdzić. |

## Rozwój

```text
components/sky_radar/   komponent ESPHome (C++ i __init__.py); logika niezależna od ESPHome
tests/                  testy jednostkowe na PC: make -C tests (g++, ASan/UBSan)
sky-radar.yaml          pakiet konfiguracji (piny, encje HA, akcje)
ci-test.yaml            konfiguracja do kompilacji w CI
home-assistant/         karta mapy z radarem i widok dashboardu
docs/                   podłączenie, kalibracja dotyku, projekt UI
```

Kompilacja i testy lokalnie (Docker):

```sh
docker run --rm -v "$PWD:/config" ghcr.io/esphome/esphome:stable compile ci-test.yaml
docker run --rm -v "$PWD:/src" -w /src --entrypoint make ghcr.io/esphome/esphome:stable -C tests
```

Błędy i propozycje zgłaszaj w [Issues](https://github.com/mryndak/esphome-sky-radar/issues); poprawki mile widziane
jako pull requesty.

## Licencja

[MIT](LICENSE). Dane: adsb.lol (ODbL), OGN (zasady OGN — szanuj prywatność pilotów), aviationweather.gov
(domena publiczna), PAŻP (publiczna mapa przestrzeni).
