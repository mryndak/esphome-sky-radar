# Projekt interfejsu (240×320, pionowo)

Wspólne elementy:

- **Pasek stanu** (18 px): godzina, tytuł ekranu (na Radarze z zasięgiem — stuknięcie zmienia zasięg), kropki
  pięciu ekranów, kropka zdrowia danych (zielona: świeże ADS-B, żółta: opóźnione, czerwona: brak), trójkąt
  z liczbą alertów (miga przy krytycznym).
- **Baner** (16 px) pod paskiem — najważniejszy niepotwierdzony alert (pomarańczowy: uwaga, czerwony: krytyczny).
- **Stopka** (20 px) — podpowiedź gestów dla bieżącego ekranu.

## 1 · Radar

Ty w środku (+), pierścienie co ⅓ zasięgu, północ u góry. Pas lotniska jako biała kreska z kodem ICAO. Samoloty
jako ikony obrócone zgodnie z kursem (szybowiec — długie skrzydła, śmigłowiec — krzyż wirnika, paralotnia — kopuła),
ślad ostatnich pozycji kropkami, etykieta (znak wywoławczy, wysokość/FL) dla ośmiu najbliższych. Wybrany lot
w ramce. Dolny panel (58 px): znak, typ i rejestracja, faza (PODEJŚCIE/LĄDOWANIE 27, START 09), trasa IATA → IATA
z miastami, wysokość z prędkością pionową, prędkość, odległość i namiar.

## 2 · Lista

Do 9 lotów, najbliższe u góry: kolorowy znacznik klasy, znak, trasa lub typ, wysokość ze strzałką pionową,
odległość, faza. Pod listą podsumowanie: rejsowe / GA i śmigłowce / szybowce i paralotnie / wojskowe.

## 3 · Szczegóły

Duży znak wywoławczy, linia lotnicza, źródło (ADS-B/OGN), faza. Pasek trasy z postępem i pozostałym dystansem,
ETA. Siatka 3×3: wysokość, prędkość pionowa, prędkość, kurs, odległość, namiar, typ, rejestracja, squawk
(czerwony przy 7500/7600/7700). Profil wysokości z ostatnich 10 minut.

## 4 · Lotnisko

Nazwa i status (OTWARTE / ZAMKNIĘTE z powodem i czasem z NOTAM, albo zapowiedź zamknięcia). Pas w użyciu
(wg ostatnich startów/lądowań, inaczej wg wiatru), róża wiatru z kierunkiem, prędkością, porywami i składową boczną.
METAR: kategoria (VFR/MVFR/IFR/LIFR), widzialność, chmury, temperatura/punkt rosy, QNH, zjawiska, surowy tekst.
Ostatnie starty i lądowania (z ADS-B) oraz liczniki dzienne. Częstotliwości radiowe (TWR, ATIS, DEL, 121,5).

## 5 · Alerty

Karty od najważniejszych: poziom (KRYTYCZNY/UWAGA/INFO), źródło (NOTAM, ADS-B, HA, system), czas obowiązywania,
tytuł i opis. Przykłady: „Lotnisko zamknięte” (NOTAM FA LC), „Pas zamknięty”, „Strefa zamknięta / ograniczona”,
„Zakłócenia GNSS”, „Squawk 7700 — niebezpieczeństwo”, „Myśliwiec / tankowiec w pobliżu”, „Brak danych ADS-B”,
alerty wysłane z Home Assistant. Stuknięcie potwierdza wszystkie i wycisza brzęczyk.

## Kolory

| Klasa | Kolor |
|---|---|
| Rejsowe | `#22d3ee` |
| GA | `#4ade80` |
| Śmigłowce | `#e879f9` |
| Szybowce | `#facc15` |
| Paralotnie, balony | `#f59e0b` |
| Wojskowe | `#fb923c` |
| Emergency | `#ef4444` (miga) |
| Inne | `#e2e8f0` |

Tło `#05080c`, panele `#0e141b`, czcionka Roboto Condensed (11/13/17/24 px).
