# Projekt interfejsu (240×320, pionowo)

Wspólne elementy:

- **Pasek stanu** (20 px, z linią u dołu): godzina, tytuł ekranu (na Radarze z zasięgiem — stuknięcie zmienia zasięg), kropki
  pięciu ekranów, kropka zdrowia danych (zielona: świeże ADS-B, żółta: opóźnione, czerwona: brak), trójkąt
  z liczbą alertów (miga przy krytycznym).
- **Baner** (17 px) pod paskiem — najważniejszy niepotwierdzony alert (pomarańczowy: uwaga, czerwony: krytyczny).
- **Stopka** (20 px) — podpowiedź gestów dla bieżącego ekranu.

## 1 · Radar

Ty w środku (+), okręgi w okrągłych odległościach (przy 40 km: 10/20/30/40) z opisami na czarnym podkładzie, wiązka radaru (turkusowa), północ u góry. Pas lotniska jako biała kreska z kodem ICAO. Samoloty
jako ikony obrócone zgodnie z kursem (szybowiec — długie skrzydła, śmigłowiec — krzyż wirnika, paralotnia — kopuła),
ślad ostatnich pozycji kropkami, etykieta na czarnym podkładzie (znak wywoławczy, wysokość/FL) dla ośmiu najbliższych. Wybrany lot
w ramce. Dolny panel (58 px): znak, typ i rejestracja, faza (PODEJŚCIE/LĄDOWANIE 27, START 09), trasa IATA → IATA
z miastami, wysokość z prędkością pionową, prędkość, odległość i namiar.

## 2 · Lista

Do 8 lotów (wiersze 26 px), najbliższe u góry: kolorowy pasek klasy, znak, trasa lub typ, wysokość ze strzałką pionową,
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

Paleta pod kątem czytelności na panelu TN: czarne tło, jasny tekst, każda klasa innym odcieniem
(w nawiasie kontrast na czarnym tle wg WCAG).

| Klasa | Kolor |
|---|---|
| Rejsowe | `#38e1ff` (13,4) |
| GA | `#a3e635` (13,9) |
| Śmigłowce | `#ff6bd5` (8,3) |
| Szybowce | `#ffe14d` (16,1) |
| Paralotnie, balony | `#ff9a3c` (9,9) |
| Wojskowe | `#b79cff` (9,2) |
| Emergency | `#ff4d4d` (6,4), miga na biało |
| Inne | `#d1d9e0` (14,7) |

| Element | Kolor |
|---|---|
| Tło | `#000000` |
| Panele / ich krawędź | `#111827` / `#374151` |
| Tekst / drugorzędny / podpowiedzi | `#ffffff` / `#c3ccd6` (12,9) / `#9aa6b2` (8,5) |
| Okręgi / okrąg zewnętrzny / ich opisy | `#2a6b50` / `#4f9c79` / `#86d0ad` (11,6) |
| Wiązka radaru | `#5eead4` |

Czcionka Roboto Condensed z wygładzaniem krawędzi (`bpp: 4`): 12 px (grubość 500) / 14 / 18 / 25 px (pogrubiona).
