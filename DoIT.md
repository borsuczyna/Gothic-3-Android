# Do zrobienia (DoIT)

Lista rzeczy, których port jeszcze nie robi albo robi po swojemu (zgadywane wartości, nasze dodatki). Dopisujemy tu
wszystko, co wyłapiemy w trakcie pracy. Przed poprawianiem danego systemu zajrzyj tutaj. Po zrobieniu punkt usuń
(albo przenieś do `CHANGELOG.md` jako poprawkę).

Oznaczenia: **[brak]** – nie ma tego w porcie; **[zgad]** – jest, ale wartości lub zachowanie zgadywane (nie z DLL ani
`.pak`); **[nasze]** – dodatek portu, którego oryginał nie ma (do sprawdzenia, czy usunąć); **[dane]** – czekamy na
plik lub log od użytkownika.

## Oświetlenie i pogoda

- **[brak]** Strefy pogody świata (`eCWeatherZone_PS`, `eCWeatherAdmin::Process`): środowisko wybieramy według
  krainy, jaskinie (środowisko Cave) i Magic_HailStorm nieobsłużone.
- **[zgad]** Skala 0,4 jasności słońca i otoczenia – port nie ma HDR gry; ekspozycja i inne ustawienia HDR z
  `ge3.ini` (ekspozycja 2,85) nieprzeniesione.
- **[brak]** Z `WeatherStates.g3ws` nieużywane: BackLight półkuli, kolor odbić (specular), ShadowDensity,
  FogStart/FogEnd (mgła portu dalej od zasięgu rysowania), chmury (grubość, kolor), Glow.
- **[zgad]** Kształt łuku słońca i księżyca portu (gra: nachylenie 60°/50° względem encji `World_MCP`); czas zgodny.
- **[dane]** Encja opadów `eCPrecipitation_PS` (tekstura, kafelki, kostka, kierunek): port szuka jej w plikach
  świata (`.wrldat`, `.wrldatasc`, `.wrl`, `.lrentdat`); gdy nie znajdzie (linia `weather: precipitation entity not
  found`), krople są białe z alfą 0,5 (nasze). Wtedy poprosić o `python probki.py swiat "\.wrldat$" "\.wrldatasc$"`.
- **[zgad]** Ziemia pod opadami szukana pionowo (`groundHeight`), gra śledzi promień wzdłuż `Direction`.
- **[brak]** Burza piaskowa Varantu i mgła: stany bez cząsteczek (tylko dźwięk wiatru) – gra ma tu pewnie mgłę i
  chmury, których port nie rysuje.
- **[brak]** Opady w jaskiniach i wnętrzach: gra zmienia środowisko strefą `eCWeatherZone_PS` (Cave bez opadów);
  port tylko pomija krople pod dachem.
- **[brak]** Zapis stanu pogody w zapisie gry (po wczytaniu losuje się od nowa).
- **[zgad]** Klimat materiału kroków (efekty `eff_step_*`) dalej według krainy, nie z pogody.

## Dźwięk

- **[brak]** Szum wody przy brzegu i rzekach: `Game.dll` `UpdateWaterSounds` 0x101bab90 (`water_coast_01.ogg`
  według odległości od oceanu z nawigacji).
- **[zgad]** Głośność dźwięków otoczenia: `Volume × MinDistance / odległość` – nasza interpretacja wygaszania FMOD.
- **[brak]** Kroki NPC (są tylko kroki bohatera).
- **[nasze]** Stare tła portu (dzień, noc, wiatr) i losowe ptaki – grają tylko bez `g3.ams`; do usunięcia, gdy
  `g3.ams` zawsze działa.
- **[brak]** Dźwięki bohatera, których port jeszcze nie ma, bo brakuje systemu (Fix 517–519):
  - dźwięk pływania `eff_ani_swim_sound_01` (kto go uruchamia – nieodczytane, pewnie zdarzenie ruchu);
  - `MissingItem` i `LastOneGone` (łuk bez strzał), `NotEnoughLP` przy zatruwaniu ostrza (`OnPlayerUseStack`).
- **[zgad]** Upadek (Fix 521): wzór obrażeń z `OnMovementModeChanged`, ale czas spadania wynika z naszej grawitacji
  `kGravity` = 2200 cm/s² (grawitacja gry jest w `Engine.dll`/PhysX, nieodczytana). Od której wysokości boli –
  sprawdzić na PC. `ZS_Acrobat` bez ruchu; `IsDeadlyDamage` (0x1002da00), efekt stanu 0x80 i gatunek 0x17 pominięte.
  Nauka `Perk_Acrobatic` przy skoku do wody po ponad 7,45 s spadania (0x10107658) – nie zrobiona.
- **[zgad]** Pływanie (Fix 522): bohater trzyma się tak, że węzeł głowy w pozie pływania jest na powierzchni;
  wynurzanie/zanurzanie 300 cm/s – nasze. Na co działa `SlowModifier` (0,375) przy brodzeniu – port mnoży prędkość
  lądową. Kamera nad wodą – nasza. Walka i broń w wodzie nie są blokowane. Zanurzenie mierzone jako głębokość wody
  nad dnem pod bohaterem (gra pyta encję wody, pole +0x18c – odczyt niepewny).
- **[zgad]** Głazy orków (Fix 523): kolejność Tilt → Hold → Lift i faz Begin/Loop/End – po nazwach; głaz się nie
  rusza (ruchy `_I_` głazu nieodtwarzane); `FO_OrcBoulder` jako nazwa – zgadnięty klucz.
- **[zgad]** Wytrych (Fix 520): animacja otwierania zamka (`gEAction_Lockpick` = 100) nieodtwarzana – bohater klęka
  jak przy zwykłej skrzyni; `FUN_10032a90` (czy ktoś widzi włamanie) pominięte.
- **[brak]** Kto uruchamia `eff_voi_fight_stumble_01..03` (stęknięcia przy zachwianiu) i `eff_ani_eat_*`/`drink_*`:
  tych nazw nie ma w `Script_Game.dll` ani `Game.dll` – pewnie zdarzenia ruchów `.xmot`, nieczytane.
- **[zgad]** Jedzenie i picie: dźwięk wybierany po nazwie przedmiotu (mięso, owoc, chleb, miska, napój) – nasze.
- **[brak]** Przerwy między kwestiami SVM według rodzaju (0x1000bc20: kategorie z różnymi czasami) – nieodczytane,
  port mówi każdą.
- **[zgad]** Głębokość pływania 200 cm, brodzenie od 65 cm (`SwimDepth`, `StepHeight` szablonów); własnych wartości
  bohatera nie czytamy. Powierzchnia wody = części modeli z materiałem wody (po nazwie materiału: `water`, `ocean`, `river`) – nasze.

## Efekty i cząsteczki

- **[brak]** Iskry i krew przy trafieniu w walce (punkt trafienia jest tylko w logu `fight: contact …`), jeśli efekty
  `g3.efm` dla trafień nie zostały jeszcze podpięte wszędzie.
- **[zgad]** `drawFires` – zgadywane płomienie, używane tylko gdy brak mapy efektów.

## Walka – śmierć, ogłuszenie, dobijanie

- **[brak]** Dobijanie leżących: `HasAttackReasonToKill` (0x100103b0) i `_AI_FinishingAttack`; akcja
  `FinishingAttack` (15) w `IsDeadlyDamage`.
- **[brak]** Pełne `Defeat` (0x10027510) po ogłuszeniu: zresetowanie celu, odzyskiwanie broni, okrzyk `BattleWon`.
- **[brak]** `OnNPCKilled`, `DefeatedByPlayer`, korekta lidera drużyny, wyjątek Talchefa przy `Kill`.
- **[brak]** Czas leżenia na Arenie (`LastPlayerAR` 0x12: 20 s, +15 życia na sekundę).
- **[brak]** Osobne animacje `ZS_Unconscious` (LieKnockOut), `ZS_LieKnockDown`, `ZS_PiercedKO` – port używa jednego
  powalenia (siadanie i wstawanie).
- **[brak]** Czary i pociski w walce (łuk, kusza, magia), a z nimi gałęzie `IsDeadlyDamage` dla czaru (zawsze zabija)
  i pocisku (Impact na człekokształtnym tylko ogłusza); mnożniki trudności Hard dla pocisków w `AssessHit`.
- **[zgad]** Nastawienie (`GetAttitude` 0x1000e3b0): port nie ma systemu nastawień. Przybliżenie: wróg portu = 4
  Hostile, reszta 2 Neutral; członek drużyny 0. Brak `GetAttitudeToPlayer`, `GetPoliticalAttitude`,
  `GetSpeciesAttitude`, `GetOutlawAttitude`, Panic (6).
- **[zgad]** Boss = `gENPCType` 2 + miasto postaci (zamiast enklawy).
- **[zgad]** Nieprzytomny ma 1 punkt życia (w porcie 0 = martwy; w grze 0).
- **[zgad]** Po śmierci bohatera po 6 s otwiera się wybór zapisu – jak robi to oryginał, nie odczytano.
- **[brak]** Przemiana bohatera (`IsTransformed`) – wyłącza ochronę początkującego.
- **[nasze]** Ochrona towarzyszy i pokojowych ludzi przed orkami (Fix 450) – ostatni cios orka ich tylko ogłusza.
- **[nasze]** Pierwsze trafienie pokojowego człowieka przez bohatera zgłasza `Attack` bez sprawdzania zasłonięcia.

## Walka – wartości zgadywane (`src/combat/data.h`, `Tuning`)

- **[zgad]** Koszty wytrzymałości: cios na paradzie 10, parowanie 4; powrót wytrzymałości (opóźnienie 0,8 s,
  ¼ przy paradzie); okno parowania 0,2 s; okno kontry 0,6 s; okno odskoku 5–45% ruchu, odległość 150 cm.
- **[zgad]** „Odczucie walki” (Fix 410): zatrzymania przy trafieniu, odrzut żywych (`livingHitImpulse`, oryginał
  tego nie ma – Fix 490 na życzenie gracza), wygięcie kości przy trafieniu (`bone_hits.h`), impuls do lalki.
- **[zgad]** Okno szkody ciosu 15–85% ruchu (gra bierze dotyk broni `gCTouchDamage_PS` przez cały ruch `_Hit_`).
- **[zgad]** Kształt tarczy (kula), długość ostrza z siatki (przybliżenie, nie kształt PhysX), masa ciała bez
  `TotalMass` z objętości kapsuły.
- **[zgad]** Ruch odskoku wybierany po słowie w nazwie; prędkość chodu w paradzie bez ruchu 160 cm/s.
- **[zgad]** Bieg w walce 450 cm/s (ludzie, orkowie), 500 (zwierzęta); kolejka atakujących (nasze, dla czytelności –
  w grze biją wszyscy).
- **[brak]** NPC grają każdy cios jako zwykły atak – `g3::rules::blowByMove` gotowe, nieużywane.
- **[zgad]** Bez wytrzymałości (poniżej 1) brak ciosu (`minStaminaToAct`) – `_AI_Attack` tego nie sprawdza; czy
  sprawdza to sterowanie gracza w silniku, nie odczytano.
- **[brak]** Numery slotów `gESlot` przyjęte po kolejności nazw w Game.dll (1 RightHand … 9 Armor); port zakłada
  przedmiot ze slotu po jego rodzaju (pancerz, tarcza, broń), nie po numerze slotu.
- **[brak]** Bazowe prędkości ruchów walki z `0x100042a0` (zwykły atak 1H 0,6, 2H 0,7, silny 1,5/1,0, wirowanie 1,3,
  parada 1,3/2,3, zachwiania 1,3–2,0; NPC: chory ×0,75, arena na trudnym ×1,25) – port gra ruchy z ich własną
  szybkością; nie wiadomo, czy gra mnoży przez nią szybkość pliku ruchu (`sAICombatMoveInstr`). Kara za wytrzymałość
  (tryb alternatywny) liczona jako stosunek (baza+kara)/baza – nasze odczytanie. Silny atak: flaga bazy 1,5 nieodczytana.
- **[brak]** Wymagania broni (`ReqAttrib`, Fix 528) tylko pokazane w opisie; gra nie pozwala założyć broni bez nich? –
  nie odczytano. `DamageHitMultiplier` z szablonu tylko w logu (silnik może go ustawiać przy każdym ciosie).
- **[zgad]** Ochrona własna bohatera (`PROT_*`) dodawana do ochrony pancerza – nasze odczytanie (start: 0, Fix 533).
- **[zgad]** Klawisz stosu `SetStackHotKey` n → miejsce n paska szybkiego wyboru (Fix 534); numeracji nie odczytano.
- **[brak]** Nienauczone stosy umiejętności (wszystkie czary i perki z `InventoryAssureStartupItems`) – port liczy tylko
  nauczone; jakość pochodni (8) i slot 6 Orkowej zguby (port zakłada ją jako broń) bez znaczenia w porcie.
- **[nasze]** Kamera (Fix 535–536): wiązka 9 promieni, zapas 25 cm; rośliny i płoty przy kamerze wycinane rastrem
  (60–170 cm). Kamery gry (`gCCameraAI`?) nie odczytano.
- **[brak]** Wymagania broni (`ReqAttrib`): log Fix 528 nie pokazał żadnych – w szablonach broni nazwa właściwości inna;
  szukać w `skan.py`.

## SI i rutyny

- **[brak]** Z `NavigationMap.xnav` nieużywane: PrefPath (drogi preferowane w strefie), przejścia ścieżek (3d),
  strefa przedmiotów użytkowych (3e), klastry (czy cel jest osiągalny), siatka stref (1).
- **[zgad]** Graf dróg z `.xnav` (Fix 514): węzeł połączenia przyczepiany do najbliższego punktu ścieżki z plików
  `.node` (do 10 m) – nasze, bo port nie zna GUID-ów ścieżek z `.node`; droga powrotna idzie wzdłuż punktów
  ścieżki, prosto tylko gdy koniec nie znalazł ścieżki. Wejście w graf: połączenia w strefie, w której stoi NPC, i
  6 najbliższych punktów w 40 m (nasze; gra szuka strefy przez `GetZone`).
- **[nasze]** Bez `.xnav` stare łączenie końców ścieżek (8 m, końce w jednej strefie).
- **[nasze]** Gdy omijanie NegZones / kół przeszkód nie pozwala dojść do celu, droga jest liczona drugi raz bez nich
  (Fix 516). Jak planer gry traktuje taki przypadek – nieodczytane.
- **[zgad]** Kolizja ze świata to trójkąty modeli, nie kształty gry: `eCCollisionShape_PS` z gotowymi siatkami
  `.xnvmsh` (`_compiledPhysic.pak`) nie jest czytane. Części z maską alfa liczą się do kolizji tylko u encji z
  kształtem kolizji (Fix 515) – które z nich gra naprawdę blokuje, nie wiadomo.
- **[zgad]** Tolerancja wysokości NegZone / kół w `blocked` (± 4 m) – nasza; gra sprawdza strefę, do której NPC
  należy (`GetZone`).

- **[zgad]** Rutyny dnia (`World::planDay`): tabela godzin 0–6 sen, 6–20 praca, 20–24 odpoczynek; jednostka czasu
  czekania (2160 jako sekundy gry) zgadywana.
- **[brak]** Losowy wolny punkt kotwicy, pełne wiązanie punktów według `RoutineNames`, rutyny zwierząt.
- **[brak]** Pełne stany i animacje `CurrentTask` dla postaci z mniej niż dwoma punktami.
- **[brak]** Picie mikstur przez NPC w walce (`SelectRoutineTask` 0x100a9440: życie < 40%, `It_Potion_Health`).

## Interfejs i ustawienia

- **[zgad]** Wybór poziomu trudności jest w menu Inne portu, nie w oknie trudności gry (`HUD_Difficulty_*`), a nazwy
  są po polsku na sztywno zamiast z tablicy napisów.
- **[zgad]** Wymagania nauki u nauczyciela (`ReqSkill1`, `ReqAttrib*`, punkty, złoto) sprawdzane przy wyborze –
  zgadywane.

## Wydajność i grzanie (Fix 524–526, nasze)

- **[nasze]** Mapa cieni rysowana co drugą klatkę (między nimi zostaje stara z jej macierzą) – cienie ruchomych
  postaci odświeżają się ~20 razy na sekundę.
- **[nasze]** Postać poza widokiem (z zapasem 7 m) nie jest pozowana ani skinowana; dalej niż 20 m – co drugą klatkę.
- **[brak]** Skinowanie postaci wciąż na CPU (gra robi to na GPU) i osobne wywołanie rysowania na każdą część
  modelu (do 7000 na klatkę w miastach) – instancjonowanie jeszcze nie zrobione.
- **[brak]** Kolizja w miastach do 900 tys. trójkątów (`collision_tris`) – do sprawdzenia, czy promień jej budowy
  nie jest za duży.

## Źródła zewnętrzne (do sprawdzania faktów)

- `georgeto/gothic3sdk` (GPL-3.0): nagłówki klas z eksportów DLL z offsetami pól (`GE_ASSERT_PROPERTY`), np.
  `g3/Engine/include/g3sdk/Engine/ge_precipitation_ps.h`, `ge_weatheradmin.h`, `ge_weatherzone_ps.h`; wyliczenia
  `EngineEnum.h`. Offsety `eCPrecipitation_PS` zgadzają się z naszym odczytem z Ghidry.
- `georgeto/g3dit` (GPL-3.0, Java): czytniki `.lrentdat`/`.node`/`.secdat` (`LrentNode`), nawigacji `.xnav`
  (`NavMap`: NavZone, NegZone, NavPath, PrefPath), opisy właściwości wszystkich klas (`classes/desc/CD.java`), wyliczenia
  (`enums/G3Enums.java`). Według niego czytamy już `.xnav` (Fix 513).
- Licencja GPL-3.0: kodu nie kopiujemy (port musiałby przejść na GPL), bierzemy tylko fakty (nazwy, układy pól,
  formaty) i sprawdzamy je w DLL i `.pak`.

## Do sprawdzenia w następnym teście (log z telefonu)

- Fix 535–536: przy ścianach, beczkach i w ciasnych chatach w Ardei obraz nie przenika przez ściany; krzak przy
  kamerze rzednie zamiast zasłaniać ekran. Jeśli „przenikanie” dotyczyło postaci (bohater lub NPC w beczkach,
  ścianach), to osobna sprawa – zrzut z miejscem.

- Fix 533–534: po Nowej grze `OnGameStartUp (0x100ad180): HP 200/200 …` i `InventoryAssureStartupItems (0x100784a0):
  It_1H_OrcSlayer_01 x1 [1] … worn It_1H_OrcSlayer_01` (bez `no template:`); Orkowa zguba w ręce, mikstury lecznicze
  na miejscu 5 paska, karta postaci: siła 100, zręczność 100, życie 200.

- Fix 532: zamiast `unknown item GUID` linie `hero start inventory: …`, `hero start slot N: …` i po Nowej grze
  `hero start equipment: slot N It_…: weapon / armour worn`; przy nierozpoznanych – nazwa pliku szablonu.
- Fix 531: przy małej wytrzymałości cios ma zwykłą szybkość i siłę (bez linii `strikes tired`).
- Fix 527: przy wczytaniu świata `hero start attributes (gCPlayerMemory_PS): N found, HP=…, STR=…` i po Nowej grze
  `hero start attributes applied: …` (albo `none in the world` – wtedy szukać atrybutów w szablonie PC_Hero).
  Karta postaci w Ardei: siła, zręczność, życie, punkty nauki jak na PC.
- Fix 528: `weapons (…): N` i linie `weapons: It_… 25 blade x1.00 STR>=…`; w opisie broni wiersze wymagań.
- Fix 529–530: w walce koszt ciosu 10 (12 w trybie alternatywnym), silny 20; w trybie alternatywnym
  `blow speed by stamina (0x100042a0, sp …)`.

- Fix 524–526: w Geldern/Ardei linie `profile: split_ms` (logic i draw niższe niż 8–12 i 10–15 ms z poprzedniego
  logu) i nowa `profile: saving shadow_maps drawn=… kept=… people_posed=… passed_over=…`; czy obraz bez błędów
  (brakujące obiekty, woda, przezroczyste części, cienie skaczące przy obracaniu kamery).
- Fix 520: skrzynia z wytrychem: `_AI_Unlock: It_Key_Lockpick used up, N left, lock opened|stays shut (PickBroke)`,
  przy ryzyku `chest …: _AI_Unlock difficulty 1, risky, roll N > 70: lockpick broke (PickBroke)` i głos.
- Fix 521: skok z wysokości: `hero landed: fell T s, damage … = N, hp …, ZS_HeavyLand` (i `hero fall motions: …`
  – czy jest ruch twardego lądowania). Porównać na PC, od jakiej wysokości bohater traci życie.
- Fix 522: `hero wade motions: …`, `hero swim motions: …`, `hero swim: feet N cm under the surface`; w wodzie
  `hero water: wade (mode 10)` / `swim (mode 7)` i `hero movement mode: swim (7), motions …`. Czy bohater pływa
  przy powierzchni (zrzut ekranu) i wychodzi na brzeg.
- Fix 523: `orc boulder … UseType 102, UseFunc OB_…` przy wczytaniu komórek, `hero orc boulder motions (N files)` i
  przy użyciu `orc boulder …: strength N, hold from …, lift from …: …`.
- Fix 517: w walce `fight: hero StartSaySVM aargh_0N (Player)` i `sounds svm_player_aargh_00: N files` – bohater
  krzyczy przy zachwianiu, `down` przy ogłuszeniu, `dead` przy śmierci.
- Fix 518: zamknięta skrzynia: `chest …, stays shut: …, hero says needkey|needlockpick|…` i głos; w walce przy
  skrzyni `interaction refused: HUD_NotDuringBattle, hero says DoesntWork`; kowadło bez składników `anvil: … not made,
  hero says missingingredients`.
- Fix 519: `collision: … water N` (N > 0 przy wodzie), `hero steps in water: N cm deep` i plusk kroków; skok do
  głębokiej wody `hero dives in: water N cm deep`.

- Fix 515: w Ardei linia `collision: N triangles … , M of them alpha-tested parts of K models with a collision
  shape: <nazwy>` – czy wśród nazw są domy; NPC i bohater nie przechodzą przez drewniane ściany.
- Fix 516: `xnav: way from … (goal not reached, planned again without them)` – NPC dochodzi mimo to.

- Fix 514: `roads: the graph of NavigationMap.xnav: N links (M on a path), K connections …`; potem przy
  prowadzeniu (przewodnik, drużyna) `roads: way of …` zamiast `the roads of the start and of the goal do not meet`.

- Fix 506–508: śmierć ostateczna, ogłuszenie (`ZS_Unconscious` w logu), ochrona początkującego, `Immortal` przy
  wczytywaniu postaci.
- Fix 504–505: dźwięki otoczenia z `g3.ams`.
- Fix 511–512: deszcz i śnieg – linie `weather: precipitation …` (czy znaleziono encję, tekstura, kafelki),
  `precipitation starts/stops`, co godzinę `precipitation N drops`; dźwięk `rain_medium_01.ogg` w deszczu, wiatr w
  śnieżycy Nordmaru i w Varancie.
- Log z 9.12: brak błędów do poprawy. „Reddock_Boar_01 joins” kilka razy to stado dzików o tej samej nazwie;
  „possible cave or roof” w Reddock to skalny nawis nad osadą (bohater chodzi na tej samej wysokości).
- Fix 509–510: linie `weather:` (wczytany plik, zmiana stanu, co godzinę kolory słońca i otoczenia); Reddock o 18.
