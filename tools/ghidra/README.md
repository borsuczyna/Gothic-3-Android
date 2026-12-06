# Dekompilacja DLL gry Ghidrą

`decompile.sh` uruchamia Ghidrę bez okna (`analyzeHeadless`) na DLL gry i zapisuje pseudokod C wszystkich funkcji,
po jednym pliku na DLL (`Script_Game.dll.c` …). Każda funkcja zaczyna się od linii `// ==== ADRES NAZWA`.

```
tools/ghidra/decompile.sh <folder Ghidry> <folder z DLL> <folder wyników> [Script_Game.dll Script.dll Game.dll Engine.dll]
```

Potrzebne: Ghidra 11.x i JDK 21. W środowisku Claude Ghidrę pobiera się z wydań na GitHubie
(`ghidra_11.4.2_PUBLIC_20250826.zip`) do scratchpadu. Czas: `Script_Game.dll` ok. 7 min, `Script.dll` ok. 2 min,
`Game.dll` i `Engine.dll` dłużej.

DLL i wynik dekompilacji zostają poza repozytorium (scratchpad). Do repozytorium trafia tylko nasza implementacja
i opis wzorów w `docs/walka.md` / `docs/formats.md`.
