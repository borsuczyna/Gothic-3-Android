# Profilowanie na Androidzie

Log jest zapisywany w `Gothic3Android/Gothic3-log.txt`. Co około 10 sekund aktywnej gry pojawiają się dwie linie
`profile:`. Okno jest zerowane po wyjściu z ekranu gry; czasy są rzeczywiste, niezależne od przyspieszenia gry i
limitu kroku symulacji. Odstęp ponad 5 s jest liczony, ale oznaczany jako możliwa pauza w tle.

- `frames`, `window_ms`, `fps`: liczba klatek, czas i średni FPS w tym oknie. `frame_ms_p95`, `p99`, `max` to
  odpowiednio 95. i 99. percentyl oraz najdłuższy odstęp między klatkami. Histogram ma rozdzielczość 1 ms i zakres
  do 1000 ms, maksimum nie jest ograniczone. `over33` i `over50` liczą klatki powyżej tych progów w ms.
- `stream_cells`, `stream_update_ms`, `stream_max_ms`: liczba wczytanych komórek, suma czasu wszystkich wywołań
  `World::update` oraz najdłuższe wywołanie w oknie. Obejmuje także przeszukiwanie i zwalnianie komórek; nie jest to
  osobny pomiar GPU. `cells`, `meshes`, `textures`, `drawn`, `player_xz`, ustawienia odległości i cieni pomagają
  porównać obciążenie i miejsca. Liczniki siatek i tekstur obejmują cache, nie rozmiar pamięci.
- `process_rss_kib` i `process_peak_rss_kib` pochodzą z `/proc/self/status` (RSS i VmHWM procesu gry); nie są
  całkowitą pamięcią urządzenia ani pełnym pomiarem pamięci GPU.
- `android_thermal_status` to stan systemu Android: 0 brak ograniczeń, 1 lekkie, 2 umiarkowane, 3 poważne,
  4 krytyczne, 5 awaryjne, 6 wyłączenie. API jest odpytywane dynamicznie; na starszych lub nieobsługujących
  urządzeniach wynik to `unavailable`. `battery_temp_c` to temperatura **baterii**, nie CPU/GPU.
  `battery_sample_age_s` wskazuje wiek ostatniego powiadomienia systemu, które nie musi przychodzić co 10 s.
  Gdy odczyt nie jest dostępny, zapisujemy `unavailable`.

Przy uruchamianiu `npc_lrentdat` i `location_node` podają liczbę plików, rozpakowanych bajtów i encji oraz sumę
czasu odczytu (`read_us`, razem z dekompresją i oczekiwaniem na archiwum) i parsowania (`parse_us`). Region wynika
z nazwy pliku; wpis `other` obejmuje także dane wspólne. `archive` wskazuje rzeczywiste archiwum wybrane przez VFS,
także gdy nadpisuje je patch. NPC i warstwy lokacji są obecnie czytane podczas inicjalizacji, a nie strumieniowane
osobno podczas przekraczania granicy regionu.

Dla każdej komórki `cell_node` podaje źródło `.node`, archiwum, rozmiar, odczyt, parsowanie i łączny czas budowy
komórki w mikrosekundach. Łączny czas obejmuje tworzenie obiektów i potrzebnych zasobów, nie tylko odczyt
`Projects_compiled.pak`. `npc_build` pojawia się przy budowie postaci trwającej co najmniej 16 ms. Wpisy pozwalają
skorelować moment zacięcia z konkretną pracą, ale same nie dowodzą, że była ona jedyną przyczyną. Pomiar nie
rozróżnia czasu GPU ani oczekiwania na wyświetlacz.

Do porównania przejdź w tych samych ustawieniach kolejno przez Myrtanę, Varant i Nordmar; zbierz też log po dłuższej
sesji. Zapisz miejsce i przybliżony czas zacięcia, a przy ostrzeżeniu telefonu o temperaturze przerwij test.
Zmniejszenie odległości widzenia lub wyłączenie cieni to istniejące opcje do osobnego porównania; nie są zmieniane
automatycznie. Bez pomiarów z telefonu nie można stwierdzić, czy i kiedy występuje throttling ani czy zmiana
ustawień ograniczy nagrzewanie.
