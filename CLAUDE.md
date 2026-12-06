# Gothic 3 Android – jak pracujemy

Port Gothic 3 na Androida: własny silnik w C++ (Tempest, Vulkan), który czyta pliki gry gracza (`.pak` z folderu
`Data`) w czasie działania. Logika oryginału (skrypty w `Script_Game.dll`) jest odtwarzana z odczytanych wzorów,
nie kopiowana.

## Zasady

- **Odpowiadamy po polsku.** Kod i komentarze w kodzie po angielsku (styl istniejących komentarzy: opis tego, co
  robi gra i dlaczego), dokumentacja (`docs/`, `CHANGELOG.md`, `README.md`) po polsku.
- **Żadnych danych gry w repozytorium ani w odpowiedziach**: archiwa, tekstury, dźwięki, teksty dialogów,
  zawartość `Data`. Same nazwy plików i struktury formatów wolno opisywać.
- **DLL gry i ich deasemblacja zostają poza repozytorium.** Do repozytorium trafia tylko nasza implementacja i opis
  (`docs/walka.md`, `docs/formats.md`: adresy funkcji, wzory, wyliczenia).
- **Wierność oryginałowi**: wartości i wzory z plików gry (szablony `.tple`, `Script_Game.dll`, nazwy animacji),
  wygląd HUD jak na PC. Gdy coś jest zgadywane – napisać to wprost w komentarzu i w odpowiedzi.
- **OpenGothic** (MIT) może służyć za wzór, z podaniem źródła.
- **Bez widocznych teleportów**: postacie, które utkną, obchodzą przeszkodę normalnym krokiem.
- **Walka i SI**: cel to dynamika jak na PC (nagrania z Winlatora) – NPC reaguje od razu, nikt nie stoi bezczynnie.

## Git

- Pracujemy na gałęzi `dev`. Wysyłanie: `git -c push.negotiate=true push -q origin dev`.
- Najpierw `git pull --rebase origin dev`: zmiany przychodzą też z innych sesji.
- Kilka poprawek z jednej tury idzie w **jednym commicie** (każda nadal ma swój numer w `CHANGELOG.md`). Opis po
  angielsku: tytuł `Fix NNN-MMM: ...`, w treści po linii na poprawkę (`Fix NNN: ...`), na końcu linie atrybucji sesji.
- `CHANGELOG.md`: każda poprawka jako kolejny numer (`- Fix NNN: ...`, na górze sekcji `## Historia`), opis
  neutralny, po polsku, co się zmieniło i dlaczego. Numer = ostatni + 1.

## Budowanie i sprawdzanie

- W środowisku Claude: `cmake` w `/tmp/g3build` (Tempest z `/tmp/tempest-probe`), potem `ninja -k 0`. Linkowanie
  i część Tempesta nie przechodzą (brak nagłówków Vulkan/X11) – liczą się tylko błędy kompilacji naszych plików
  (`src/*.cpp`, `shader/*`). Sprawdzić, że `*.cpp.o` / `*.sprv` są nowsze od źródeł.
- Na telefonie (Termux): `build-g3.sh` buduje APK do `Download`.
- W odpowiedzi zawsze uczciwie: „kompiluje się, w grze nie sprawdzone”, dopóki użytkownik nie przetestuje.

## Testy użytkownika

Użytkownik gra na telefonie (Adreno 840) i odsyła:

- **log** `<folder Gothic 3>/Gothic3Android/Gothic3-log.txt` (tam też `settings.ini` i `saves/`; awaryjnie
  `Download/Gothic3-log.txt`). Log czytać w całości; nowe funkcje zostawiają w nim ślad (linie z nazwą rzeczy,
  liczbami, przyczyną), żeby po jednym teście było wiadomo, co zadziałało;
- **zrzuty ekranu i nagrania** (także z PC przez Winlator do porównań). Duże nagrania nie przejdą przez Dysk
  Google (pobieranie jako tekst) – lepiej klatki z `ffmpeg` albo krótkie części wysłane w rozmowie;
- **listy nazw plików gry** z `tools/probki.py` w Termux (uruchamiane w `~/Gothic-3-Android/tools`):

  ```
  python probki.py NAZWA "REGEX" [REGEX...] --list
  ```

  Wynik: `Download/lista_NAZWA.txt`, same nazwy (bez danych gry). Zawsze podawać pełne polecenie z NAZWĄ.
- **raport całej gry** z `tools/skan.py` (`python skan.py`, wynik `Download/skan.txt`): klasy i właściwości szablonów,
  encji i materiałów z wartościami, wyliczenia, ruchy według aktora, nagłówki plików. Najpierw tu szukać, zanim
  poprosi się o próbki.

## Szybsza praca: najpierw dane, potem DLL

Cel: w jednej turze przenieść cały system gry (kilka–kilkanaście poprawek w jednym commicie), a nie jedną rzecz na
jeden test. Kolejność:

1. **Raport danych gry – `tools/skan.py`** (Termux: `cd ~/Gothic-3-Android/tools && python skan.py`, wynik
   `Download/skan.txt`; szybka próba `--only REGEX`, luźne pliki `--dir FOLDER`). Jeden przebieg po wszystkich
   archiwach: klasy `*_PS` z właściwościami, typami i wartościami (szablony, encje, materiały), wszystkie wartości
   wyliczeń, klasy encji według regionu, materiały według `BlendMode`/`MaskReference`, ruchy według aktora, nagłówki
   plików (nietypowe z nazwami). Same nazwy i liczby, teksty gry jako `<text>`. Z raportu wynika, **czego** jeszcze
   nie czytamy (klasy, właściwości, wartości wyliczeń, nieczytane modele). Najpierw szukać tutaj, zanim poprosi się
   o próbki albo log; o świeży raport prosić po większych zmianach czytników.
2. **Dekompilacja DLL** (`Script_Game.dll`, `Game.dll`, `Engine.dll`) – **jak** gra to robi. Pseudokod C zamiast
   czytania asemblera funkcja po funkcji: w środowisku Claude Ghidra 11.4 bez okna (`tools/ghidra/decompile.sh`, pobierana z wydań
   na GitHubie do scratchpadu, JDK 21 jest w systemie), `Game.dll` ma eksportowane nazwy klas i metod. DLL i wynik dekompilacji
   tylko w scratchpadzie, **nigdy w repozytorium** (scratchpad bywa czyszczony – wtedy poprosić o DLL ponownie). Do
   repozytorium trafia nasza implementacja i opis w `docs/walka.md` / `docs/formats.md` (adresy funkcji, wzory,
   wyliczenia), jak dotąd.

Z obu naraz: plan paczki (np. zamki z minigrą wytrycha, perki, stany SI `ZS_*`, handel), implementacja całego
systemu, jeden commit, jeden test użytkownika. Nowe rzeczy zostawiają ślad w logu, żeby jeden test wystarczył.

## Układ kodu

- `src/world.cpp/.h` – świat, postacie, SI i walka (`updateNpcs`), animacje bohatera, kolizje, rysowanie.
- `src/viewer.cpp/.h` – sterowanie, kamera, HUD, menu, rozmowy, dziennik, zapis/wczytanie, historia (`storyUpdate`).
- `src/dialog.cpp/.h` – warunki rozmów i zadań (`gEInfoCondType`), cele zadań.
- `src/g3/` – formaty plików gry (pak, xact, xmot, ximg, infos, przedmioty) i `rules.h` (wzory skryptów).
- `shader/` – GLSL (świat: `mesh.vert/frag`, woda, niebo, UI).
- `docs/formats.md` – formaty plików; `docs/walka.md` – walka i SI odczytane z `Script_Game.dll`.
- `tools/` – skrypty Pythona (archiwa, deasemblacja, listy nazw).
