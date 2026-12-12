# Sky Radar w Home Assistant — widok z mapą i radarem

Karta `custom:sky-radar-map-card` pokazuje to samo co ekran TFT, ale na prawdziwej mapie: pierścienie zasięgu,
obracającą się wiązkę (samolot rozbłyska przy przejściu), ikony obrócone zgodnie z kursem i pokolorowane jak na
urządzeniu, ślady, etykiety (znak, FL/wysokość, strzałka pionowa) dla 8 najbliższych, miganie przy squawk
7500/7600/7700, baner z alertem urządzenia i panel szczegółów po stuknięciu w samolot (typ, rejestracja,
trasa z adsbdb, wysokość, prędkość pionowa, prędkość, kurs, odległość, namiar, squawk, linki do adsb.lol i FR24).

Style mapy (przycisk w prawym górnym rogu, wybór zapamiętywany w przeglądarce): **Ciemna**, **Satelita**, **Jasna**
(Esri, bez klucza) i **OSM**. Środek i zasięg zmieniają się razem z encjami urządzenia (*Szerokość/Długość
geograficzna*, *Zasięg*); przycisk ⌖ wraca do pełnego zasięgu, ◔ włącza/wyłącza wiązkę. Pozycje między odczytami
są ekstrapolowane z prędkości i kursu, więc samoloty płynnie się przesuwają.

![Widok Radar](radar-view.jpg)

## Pliki

| Plik | Gdzie |
|---|---|
| `www/sky-radar-map-card.js` | `/config/www/` → zasób dashboardu `/local/sky-radar-map-card.js?v=1.0.2` (typ *JavaScript module*) |
| `packages/sky_radar_map.yaml` | sensor REST `sensor.sky_radar_ads_b` (adsb.lol co 10 s) + wykluczenie z `recorder` |
| `dashboard/radar-view.yaml` | widok *Radar* (typ sections) — mapa + wszystkie encje Sky Radar |

## Instalacja

1. Skopiuj `www/sky-radar-map-card.js` do `/config/www/`.
2. *Ustawienia → Panele → ⋮ → Zasoby → Dodaj*: `/local/sky-radar-map-card.js?v=1.0.2`, typ *JavaScript module*
   (po każdej aktualizacji pliku podbij `?v=`).
3. Dodaj sensor REST i wykluczenie z bazy z `packages/sky_radar_map.yaml`, sprawdź konfigurację i **zrestartuj HA**.
4. W dashboardzie dodaj widok i wklej `dashboard/radar-view.yaml`.

Dlaczego sensor REST, a nie dane z urządzenia: ESP32 nie wysyła do HA listy samolotów (tylko liczniki i teksty),
a adsb.lol nie pozwala na zapytania z przeglądarki (brak CORS). HA pyta to samo API co urządzenie, o ten sam obszar.
Biblioteka Leaflet jest ładowana z unpkg.com, kafelki mapy z Esri/OSM — przeglądarka potrzebuje internetu.
Szybowce i paralotnie z OGN są tylko na urządzeniu (strumień APRS), na mapie są te, które nadają ADS-B.
