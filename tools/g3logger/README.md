# G3 DLL Logger (PC)

Zastępczy `Script_Game.dll` dla **oryginalnej gry na PC**. Ładuje prawdziwy `Script_Game.dll`, przekazuje mu
wszystko bez zmian i zapisuje do pliku, co skrypty robią w czasie gry:

- wejścia do stanów SI `ZS_*`, poleceń `_AI_*`, zdarzeń `On*` i rutyn `Rtn_*` (kto, z kim, jaki cel);
- funkcje (`Is*`, `Can*`, `Get*`…) z argumentami i wynikiem;
- wywołania silnika ze skryptów: `PSRoutine::SetState/SetTask/FullStop/ContinueRoutine`, `Entity::StartGoto`,
  `Kill`, `Teleport`, `StartSaySVM`, `PSNpc::SetCurrentTarget`, powód ataku, postawa wobec gracza,
  `PSNavigation::SetRoutine`, `gCScriptAdmin::CallScriptFromScript/RunScriptFunction`;
- co jakiś czas pozycję bohatera;
- **każdą inną funkcję silnika**, którą woła oryginał (Script.dll, Game.dll, Engine.dll): wszystkie są liczone, a te
  z fragmentem nazwy z `ImportInclude` zapisywane (`~ POSTAĆ: nazwa`; przypisanie właściwości `??4Property…` z
  wartością, np. `LastPlayerCrime = 3`) – kradzież, przestępstwa, drużyna, ekwipunek, efekty, komunikaty;
- **statystykę** co `StatsEverySeconds` s: ile razy wołano każdy skrypt i każdą funkcję silnika (`stats scripts …`,
  `stats engine …`) – co gra naprawdę uruchamia w danym miejscu;
- **polecenia skryptów rozmów** (`# dialog command Give id1=… id2=…`), które wykonuje `IS_Running_ProcessInfo`.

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

```
  12.351   ~ NAZWA: ??4PropertyLastPlayerCrime@PSNpc@@QAEAAV01@ABW4gEPlayerCrime@@@Z = 3 (4.2e-45)   inna funkcja silnika
  12.352   # dialog command SetGameEvent id1=Kliff_IsFree id2=                                        polecenie rozmowy
  60.000 stats scripts (60 s, 87 different): ZS_HangAround x412 IsGateGuard x300 ...                   statystyka
  60.000 stats engine (60 s, 210 different): ?GetPosition@Entity@@... x9123 ...
```

Czas jest w sekundach od startu. Powtórzenia tego samego wywołania tej samej postaci są zwijane (`RepeatMs`), a
zapisywane są tylko postacie w promieniu `Radius` cm od bohatera.

## Budowanie

`build.sh` (MinGW `i686-w64-mingw32-g++`). Jedyny eksport to `_ScriptInit@0`, tak jak w oryginale. Każdy wpis
pięciu tablic skryptów jest zamieniany na krótki łącznik (`push i; jmp g3_entry`). Wywołania silnika są
podpinane przez tablicę importów oryginału (IAT).

## Katalog skryptów (bez gry)

`tools/skrypty_katalog.py <Script_Game.dll>` wypisuje dla każdego skryptu (i funkcji pomocniczych, które wołają)
wołane skrypty, funkcje silnika, napisy (stany, polecenia SI, klucze SVM, szablony, zdarzenia) i stałe liczbowe
z `.rdata`. Wymaga `pip install pefile capstone`. Wynik (same nazwy i liczby) zostaje poza repozytorium. Razem z
logiem loggera daje obraz logiki gry: katalog mówi, co skrypt *może* zrobić, log – co zrobił w danym miejscu gry.
