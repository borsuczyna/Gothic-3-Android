# G3 DLL Logger (PC)

Zastępczy `Script_Game.dll` dla **oryginalnej gry na PC**. Ładuje prawdziwy `Script_Game.dll`, przekazuje mu
wszystko bez zmian i zapisuje do pliku, co skrypty robią w czasie gry:

- wejścia do stanów SI `ZS_*`, poleceń `_AI_*`, zdarzeń `On*` i rutyn `Rtn_*` (kto, z kim, jaki cel);
- funkcje (`Is*`, `Can*`, `Get*`…) z argumentami i wynikiem;
- wywołania silnika ze skryptów: `PSRoutine::SetState/SetTask/FullStop/ContinueRoutine`, `Entity::StartGoto`,
  `Kill`, `Teleport`, `StartSaySVM`, `PSNpc::SetCurrentTarget`, powód ataku, postawa wobec gracza,
  `PSNavigation::SetRoutine`, `gCScriptAdmin::CallScriptFromScript/RunScriptFunction`;
- co jakiś czas pozycję bohatera.

Log służy do porównania z portem: te same miejsca (np. Ardea, rozmowy w mieście, walka) na PC i na telefonie.
Logger nie zmienia działania gry. Zapisuje tylko nazwy skryptów, nazwy encji i liczby, bez danych gry.

## Instalacja (ta sama wersja `Script_Game.dll`, co analizowana w `docs/walka.md`)

1. W folderze gry utwórz katalog `G3Logger` (obok `scripts`, `Data`).
2. Przenieś oryginalny `scripts\Script_Game.dll` do `G3Logger\Script_Game_orig.dll`.
3. Skopiuj `Script_Game.dll` loggera do `scripts\`.
4. Opcjonalnie skopiuj `g3logger.ini` do `G3Logger\` i zmień ustawienia.
5. Uruchom grę. Log jest zapisywany do `G3Logger\g3dll-log.txt` i zaczyna się od nowa przy każdym uruchomieniu.

Odinstalowanie: usuń logger z `scripts\` i przenieś `Script_Game_orig.dll` z powrotem jako
`scripts\Script_Game.dll`.

Jeżeli brakuje `Script_Game_orig.dll`, w logu jest linia `ERROR`, a gra nie ma skryptów. Przy pierwszych liniach
logu widać, ile funkcji silnika i wywołań udało się podpiąć (`engine functions`, `engine calls watched`,
`scripts watched`).

## Format logu

```
  12.345 > state ZS_HangAround self=NAZWA other=- target=-       wejście do skryptu
  12.346   * NAZWA: SetState ZS_Smalltalk_Leader                  wywołanie silnika (wcięcie = zagnieżdżenie)
  12.350   IsXyz(self=NAZWA other=NAZWA arg=0) = 1                funkcja z wynikiem
```

Czas jest w sekundach od startu. Powtórzenia tego samego wywołania tej samej postaci są zwijane (`RepeatMs`), a
zapisywane są tylko postacie w promieniu `Radius` cm od bohatera.

## Budowanie

`build.sh` (MinGW `i686-w64-mingw32-g++`). Jedyny eksport to `_ScriptInit@0`, tak jak w oryginale. Każdy wpis
pięciu tablic skryptów jest zamieniany na krótki łącznik (`push i; jmp g3_entry`). Wywołania silnika są
podpinane przez tablicę importów oryginału (IAT).
