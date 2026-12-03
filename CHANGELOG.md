# Changelog

## NOWE
1. Odczyt rozmieszczenia obiektów świata z plików `.node`
2. Odczyt tekstur `.ximg` (DXT1/DXT5) i eksport do DDS/PNG
3. Odczyt materiałów `.xshmat`
4. Odczyt siatek `.xcmsh` i eksport do OBJ
5. Odczyt szablonów `.tple` (GENOMFLE)

## Historia

### 0.0.2 – świat
- Fix 6: Odczyt rozmieszczenia obiektów z sektorów `.node` (siatka i macierz świata każdej encji), opis podziału świata na sektory i komórki.

### 0.0.1 – narzędzia do formatów danych
- Fix 1: Odczyt i rozpakowywanie archiwów `.pak` (G3V0), w tym podkatalogów i kompresji zlib.
- Fix 2: Odczyt kontenera GENOMFLE (tablica napisów, bloki właściwości) – szablony `.tple`.
- Fix 3: Odczyt siatek `.xcmsh` (strumienie wierzchołków, indeksy) i eksport do OBJ.
- Fix 4: Odczyt materiałów `.xshmat` (shadery Default i Skin, samplery tekstur).
- Fix 5: Odczyt tekstur `.ximg` (DXT1/DXT5, mipmapy) i eksport do DDS/PNG.
