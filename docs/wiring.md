# Podłączenie ekranu do ESP32-32U

![Schemat](wiring.svg)

Ekran 2,8" (ILI9341) i jego kontroler dotyku XPT2046 dzielą jedną magistralę SPI. Linie SCK, MOSI i MISO łączysz
równolegle (SCK + T_CLK → GPIO18, SDI + T_DIN → GPIO23, SDO + T_DO → GPIO19), a każdy układ ma własny pin CS.

| Pin modułu | ESP32 | Kolor na schemacie | Do czego |
|---|---|---|---|
| VCC | 3V3 | czerwony | zasilanie |
| GND | GND | szary | masa |
| CS | GPIO5 | pomarańczowy | wybór ekranu |
| RESET | GPIO17 | fioletowy | reset ekranu |
| DC | GPIO16 | różowy | dane / komenda |
| SDI (MOSI) | GPIO23 | niebieski | dane do ekranu |
| SCK | GPIO18 | żółty | zegar SPI |
| LED | GPIO21 | biały | podświetlenie (PWM) |
| SDO (MISO) | GPIO19 | zielony | dane z ekranu |
| T_CLK | GPIO18 | żółty | zegar SPI (wspólny) |
| T_CS | GPIO14 | turkusowy | wybór dotyku |
| T_DIN | GPIO23 | niebieski | dane do dotyku (wspólne) |
| T_DO | GPIO19 | zielony | dane z dotyku (wspólne) |
| T_IRQ | GPIO27 | limonkowy | sygnał „dotknięto” |

Opcjonalnie pasywny brzęczyk: GPIO26 → (+), GND → (−).

Piny czytnika kart SD (SD_CS, SD_MOSI, SD_MISO, SD_SCK) zostaw niepodłączone.

## Wskazówki

- **Zasilanie.** VCC do 3V3 działa z typowym modułem (stabilizator na płytce przy 3,3 V daje lekko niższe napięcie,
  co nie przeszkadza). Możesz też podać 5V z pinu 5V/VIN — wtedy zworka **J1 musi być otwarta** (fabrycznie jest).
  Nigdy nie zwieraj J1 przy zasilaniu 5V.
- **Podświetlenie.** Gdy ekran zostaje ciemny, podłącz na próbę LED bezpośrednio do 3V3. Jeśli wtedy świeci,
  sprawdź przewód do GPIO21.
- **Biały ekran** oznacza zwykle brak komunikacji: sprawdź CS, DC, RESET, SCK i MOSI.
- **Dotyk nie reaguje:** sprawdź T_CS (GPIO14) i T_IRQ (GPIO27), potem skalibruj — [touch-calibration.md](touch-calibration.md).
- **Przewody** trzymaj krótkie (do ~15 cm), bo SPI pracuje z częstotliwością 40 MHz. Przy zakłóceniach obniż
  `data_rate` w `sky-radar.yaml` do 20 MHz.
- ESP32-32U ma złącze U.FL i **wymaga zewnętrznej anteny WiFi**. Bez niej zasięg jest minimalny.
