# Kalibracja dotyku (XPT2046)

Kontroler dotyku zwraca surowe wartości 0–4095, które trzeba przeliczyć na piksele ekranu. Domyślne wartości
w `sky-radar.yaml` pasują do większości modułów, ale warto je dopasować.

1. W pliku urządzenia ustaw tymczasowo poziom logów na DEBUG:
   ```yaml
   logger:
     level: DEBUG
   ```
2. Wgraj firmware i otwórz logi (ESPHome → *Logs*).
3. Dotknij rysikiem lub paznokciem kolejno czterech rogów ekranu. W logach zobaczysz:
   `Dotyk x=... y=..., surowe x=1234 y=567`.
4. Zanotuj najmniejsze i największe surowe wartości X i Y. Wpisz je w substitutions:
   ```yaml
   substitutions:
     touch_x_min: "280"
     touch_x_max: "3860"
     touch_y_min: "340"
     touch_y_max: "3860"
   ```
5. Jeśli dotyk trafia w odbicie lustrzane albo osie są zamienione, ustaw `touch_mirror_x`, `touch_mirror_y` lub
   `touch_swap_xy` na `"true"`.
6. Przywróć poziom logów (INFO) i wgraj ponownie.

Sprawdzenie: na ekranie *Lista* stuknięcie w wiersz powinno otworzyć dokładnie ten lot.
