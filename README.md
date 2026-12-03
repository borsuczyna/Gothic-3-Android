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
