# Gothic-3-Android

Otwarta, pisana od zera reimplementacja silnika Genome pozwalająca uruchomić
**Gothic 3** na Androidzie (Vulkan, sterowanie dotykowe). Projekt jest na wczesnym etapie:
obecnie rozpracowywane są formaty plików gry.

> Wymagana własna kopia Gothic 3. Repozytorium nie zawiera żadnych danych gry – zobacz [NOTICE.md](NOTICE.md).

## Stan prac

| Element | Format | Stan |
|---|---|---|
| Archiwa | `.pak` (G3V0) | ✅ odczyt i rozpakowywanie |
| Teksty / dialogi | `stringtable.ini` (UTF-16) | ✅ |
| Szablony obiektów | `.tple` (GENOMFLE) | ✅ większość, brak wariantu bez nagłówka GENOMFLE |
| Siatki statyczne | `.xcmsh` | ✅ geometria, UV, normalne |
| Materiały | `.xshmat` | ✅ właściwości, ⏳ połączenia węzłów |
| Tekstury | `.ximg` (DXT1/DXT5) | ✅ |
| Świat / sektory | `.node`, `.sec`, `.lrent` | ✅ pozycje obiektów, ⏳ NPC i podgląd |
| Postacie, animacje | `.xact`, `.xmot` | ❌ |
| Logika gry | (DLL oryginału) | ❌ do napisania od nowa |

Szczegóły formatów: [docs/formats.md](docs/formats.md).

## Aplikacja na Androida (przeglądarka świata, wersja 0.2)

Wczytuje świat prosto z archiwów `.pak` gry i pozwala swobodnie latać kamerą. Start jest pod Geldern, komórki świata
doładowują się wokół kamery w trakcie lotu, a dalej widać uproszczony świat.

**Sterowanie:** lewa połowa ekranu – wirtualna gałka ruchu (dalej od środka = szybciej), prawa połowa – rozglądanie.
Na PC to samo myszą oraz W/A/S/D, Q/E (dół/góra), Shift (szybciej).

**Dane gry:** skopiuj na telefon folder `Data` z Gothic 3 (wystarczą `Projects_compiled.*`, `_compiledMesh.*`,
`_compiledMaterial.*`, `_compiledImage.*`, razem z plikami `.p00`, `.p01`…) w dowolne miejsce. Pierwszy ekran aplikacji
prosi o dostęp do plików i pozwala wskazać folder gry albo jego folder `Data` (foldery z danymi oznaczone ★).
Wybór zapisuje się w `g3path.txt` w folderze aplikacji. Czerwony ekran = nie znaleziono danych;
log jest w `<folder Gothic 3>/Gothic3Android/Gothic3-log.txt` (obok `Data`, tam też zapisy gry w `saves/`); gdy tego folderu nie da się zapisać – w `Download/Gothic3-log.txt`.

**Budowanie w Termuxie** (z gotowym środowiskiem OpenGothic-Android): `./build-g3.sh` – za pierwszym razem pobiera Tempest
i konfiguruje CMake tym samym toolchainem co `~/OpenGothic-Android/build/android`. APK trafia do `Download/Gothic3.apk`.

**Budowanie na PC:** `cmake -S . -B build && cmake --build build`, uruchomienie: `build/gothic3/gothic3 "D:/…/Gothic 3/Data"`.
Wymaga Vulkan SDK (nagłówki i `glslangValidator`). Program `g3check` sprawdza odczyt pojedynczych plików.

## Narzędzia (Python 3)

W katalogu `tools/` znajdują się skrypty do badania danych gry:

```
python tools/g3pak.py Strings.pak            # lista plików w archiwum
python tools/g3pak.py Strings.pak out        # rozpakowanie do katalogu out
python tools/genomfle.py plik.tple           # właściwości szablonu / materiału
python tools/xcmsh.py model.xcmsh model.obj  # siatka -> OBJ
python tools/ximg.py tekstura.ximg           # tekstura -> DDS (+ PNG z Pillow)
python tools/g3node.py sektor.node           # obiekty sektora: siatka + macierz świata
python tools/g3world.py --meshes meshout --materials mat --images img --out geldern.glb geldern_cells Geldern_City  # fragment świata -> .glb
```

## Plan

1. Loader świata (sektory i obiekty) i podgląd mapy na PC.
2. Aplikacja na Androida: renderer Vulkan, kamera swobodna, sterowanie dotykowe.
3. Postacie i animacje.
4. Rozgrywka: fizyka, AI, dialogi, questy.

## Licencja

Kod źródłowy: [MIT](LICENSE). Gothic 3 i jego dane należą do THQ Nordic – [NOTICE.md](NOTICE.md).

## Próbki plików gry na telefonie (Termux)

```
termux-setup-storage            # raz: dostęp do pamięci telefonu
pkg install python
cd ~/Gothic-3-Android/tools
python probki.py NAZWA "WZORZEC" ["WZORZEC" ...]
```

Wynik trafia do `Download/probki_NAZWA.zip`. Pliki gry służą tylko do analizy – nie publikuj ich.

**Kod z innych projektów:** dekoder filmów Bink (`lib/bink`) pochodzi z OpenGothic (https://github.com/Try/OpenGothic,
licencja MIT); jak podaje jego autor, oparty jest na kodzie biblioteki ffmpeg (LGPL 2.1+) – szczegóły w `lib/bink/README.md`.
