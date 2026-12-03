# Changelog

## NOWE
1. Odczyt wszystkich wariantów siatek `.xcmsh` (GENOMFLE, wiele submeshy)
2. Eksport fragmentu świata do glTF (`.glb`) z teksturami
3. Odczyt rozmieszczenia obiektów świata z plików `.node`
4. Odczyt tekstur `.ximg` (DXT1/DXT5) i eksport do DDS/PNG
5. Odczyt materiałów `.xshmat`

## Historia

### 0.0.2 – świat
- Fix 9: Obsługa siatek `.xcmsh` w kontenerze GENOMFLE (m.in. lochy, teren, część obiektów), kolejne typy strumieni UV, odnajdywanie kolejnych submeshy po nagłówku.
- Fix 8: Obsługa siatek `.xcmsh` z nagłówkiem obiektu (nazwa + GUID) i wieloma submeshami; `g3world.py` czyta zasoby bezpośrednio z archiwów `.pak`/`.p0x`.
- Fix 7: Narzędzie `g3world.py` składające sektory świata w jeden plik `.glb` (siatki, transformacje, tekstury diffuse); poprawione rozpoznawanie macierzy encji ze skalą.
- Fix 6: Odczyt rozmieszczenia obiektów z sektorów `.node` (siatka i macierz świata każdej encji), opis podziału świata na sektory i komórki.

### 0.0.1 – narzędzia do formatów danych
- Fix 1: Odczyt i rozpakowywanie archiwów `.pak` (G3V0), w tym podkatalogów i kompresji zlib.
- Fix 2: Odczyt kontenera GENOMFLE (tablica napisów, bloki właściwości) – szablony `.tple`.
- Fix 3: Odczyt siatek `.xcmsh` (strumienie wierzchołków, indeksy) i eksport do OBJ.
- Fix 4: Odczyt materiałów `.xshmat` (shadery Default i Skin, samplery tekstur).
- Fix 5: Odczyt tekstur `.ximg` (DXT1/DXT5, mipmapy) i eksport do DDS/PNG.
