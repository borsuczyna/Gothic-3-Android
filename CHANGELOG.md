# Changelog

## NOWE
1. Zadania i dziennik: zadania z plików gry, strona dziennika jak w oryginale
2. Rozmowy z postaciami z dialogów gry, z polskim dubbingiem
3. Interfejs jak w oryginale: ekwipunek z kartą postaci i opisem przedmiotu, pasek szybkiego wyboru i paski stanu w ramkach gry, ekran wczytywania, wybór zapisu z miniaturami
4. Imiona mieszkańców nad głową, przycisk akcji z ikoną rozmowy przy postaci
5. Walka mieczem, ekran wczytywania, paski życia, wytrzymałości i many
6. Zapis i wczytywanie gry (5 miejsc)
7. Podnoszenie przedmiotów, ekwipunek, pasek szybkiego wyboru, edytor układu przycisków
8. Bohater z gry: ciało, głowa z oczami, animacje stania, chodu, biegu i bezczynności
9. Ogień i światła nocą, dźwięki świata, kroki bohatera

## Historia

### 0.3.0 – przedmioty i drzewa
- Fix 92: Pełny ekran w grze i w launcherze: bez paska stanu i przycisków nawigacji Androida (pokazują się na chwilę po przesunięciu od krawędzi), obraz także pod wycięciem aparatu.
- Fix 142: Spokojne zwierzęta (ptaki, owce, jelenie, króliki, kury, chrząszcze…) nie atakują; w logu liczba stworów każdego rodzaju.
- Fix 141: Ustawienia w grupach (Grafika, Dźwięk, Wydajność, Sterowanie, Inne), „Wróć” pod każdą grupą i listą grup; klawisz wstecz telefonu cofa w menu (w grze otwiera pauzę). Po śmierci bez samoczynnego wczytywania: bohater leży, napis „Nie żyjesz – wczytaj grę z menu”.
- Fix 140: Muzyka śmierci: `myrtana_dead_day_01.ogg` (wcześniej trafiało w `deathvalley_explore_day_01` – muzykę Doliny Śmierci).
- Fix 139: Śmierć bohatera: muzyka świata i walki milknie od razu; muzyka śmierci tylko z utworu wyraźnie tak nazwanego (szukanie „dead”/„tod” trafiało w utwór pustyni); po wczytaniu gry muzyka śmierci gaśnie.
- Fix 138: Plan dnia, krok 2: nawigacja miast z gry (`…_NavZones_01_SHyb.node`): pokoje (małe strefy `gCNavZone_PS` – wnętrza domów, piętra) i ścieżki między nimi (`gCNavPath_PS` – drzwi, schody); droga przez najmniej drzwi, punkty ścieżek po kolei, wysokość schodów z drogi; między domami na wprost. Menu pauzy: „Przeczekaj 3 godziny”.
- Fix 137: Plan dnia, krok 1: miejsca ludzi z gry (`WorkingPoints`/`RelaxingPoints`/`SleepingPoints` w ich encjach – GUID-y encji w węzłach miasta: ławki, stołki, miejsca do stania, rozmowy, warty). Pory: 7–19 praca, 19–23 odpoczynek, 23–7 sen (własne, gra liczy je skryptem); brak miejsca – poprzednie, inaczej dom. Blisko bohatera postać idzie tam (ruch chodu, na wprost, bez nawigacji) i siada na ławce/stołku (`SitBench`), przy ognisku (`SitGround`), śpi w łóżku (`SleepBed`) albo stoi; daleko – jest tam od razu. Rozmówca bohatera zostaje na miejscu.
- Fix 136: Filmy gry (`Data/Video/*.bik`): na starcie loga (`Publisher`, `G3_Logo_01..04`), przed nową grą intro (`G3_Intro`); dotknięcie pomija film. Dekoder Bink z OpenGothic (`lib/bink`, MIT, oparty na ffmpeg – LGPL), klatki YUV → RGB w shaderze, dźwięk filmu przez urządzenie dźwięku gry. Ustawienia: „Filmy” (wł./wył.). Orkowie z Ardei na razie nie atakują (`orcsHostile`).
- Fix 135: Dźwięki walki z plików gry: świst miecza bohatera (`sfx_ani_fight_whoosh_*`), trafienie w ciało (`sfx_col_fight_wh_me_fl_*`), zbity cios na bloku (`sfx_col_fight_wh_me_me_*`), świst topora orka, dobycie i schowanie miecza (`sfx_ani_fight_draw/undraw_sword_*`); głos bohatera to `SVM_Player_*` (jęk przy trafieniu); muzyka walki bez odrzuconych wersji i efektów (`myrtana_fight_day_01`).
- Fix 134: Walka: bohater zatacza się od ciosu najwyżej co 2,5 s i nie w trakcie własnego ciosu ani bloku (kilku orków trzymało go w ciągłym zachwianiu i nie mógł oddać); muzyka walki z plików gry (utwór z „fight” w nazwie) zamiast muzyki zwiedzania, póki trwa walka i 8 s po niej.
- Fix 133: Walka: okrzyki z głosów gry (SVM według `Voice` szablonu: na widok bohatera `DieEnemy`/`Intruder`, przy ranie `Aargh`, przy śmierci `Dead`, po pokonaniu bohatera `BattleWon`; bohater `PC_Hero` `Aargh`). Bohater zatacza się od ciosów; pokonany przez orków pada, leży i po chwili wstaje; zabity przez zwierzę lub potwora umiera (ruch śmierci, muzyka śmierci z plików gry), po czym otwiera się wczytywanie gry.
- Fix 132: Ustawienia: tryb testowy – najmocniejszy miecz paladyna (albo najmocniejszy jednoręczny) w dłoni i zbroja paladyna w plecaku; zbroi nie da się jeszcze założyć, więc w zastępstwie bohater dostaje 1/4 obrażeń.
- Fix 131: Walka: wrogowie z bronią w prawej ręce (pierwszy przedmiot ich zestawu `TS_Weaponry_*` z szablonu, odszukany po GUID), z ruchami dwuręcznymi orków (stanie, bieg, zamach, cios); obrażenia broni dodają 1/10 do ich ciosu.
- Fix 130: Walka, krok 1: wrogowie (stwory oraz najeźdźcy Ardei) w pobliżu biegną do bohatera i biją (zamach, cios; blok zatrzymuje); ciosy bohatera ranią ich (zachwianie), bez życia padają i leżą. Życie wroga z poziomu jego szablonu (40 + 12 × poziom), cios bohatera 10 + siła + 1/4 obrażeń broni, cios wroga 8 + poziom. Pokonany bohater wstaje z 30% życia, wrogowie odczekują chwilę. Doświadczenie za zabitych, polegli w zapisie. Wartości liczbowe są własne (gra liczy je skryptem).
- Fix 129: Stwory tylko z encji postaci (`gCNPC_PS`), z plikiem ciała za blokiem `eCVisualAnimation_PS` – przedmioty świata (szkatuły, kielichy) dawały fałszywe krwiopijce.
- Fix 128: Aktorzy: koniec kawałka opisu (16) liczony po jego napisach – głowy z błędnym rozmiarem w nagłówku (Diego) wczytywały się bez siatek i postać stała bez głowy.
- Fix 127: Orkowie, gobliny, topielce, wilki, ścierwojady i inne stwory w świecie: rozpoznawane po ciele `G3_<Rodzaj>_Body_*` (orkowie z głową i szkieletem `G3_Orc_Skeleton`), stoją na swoich miejscach z ruchami spoczynku swojego rodzaju; wczytywane też pliki stworów lokacji (obozy orków, stwory fabularne).
- Fix 126: Osoby tylko z włączonych sektorów (bajt włączenia w `.sec`); dialogi włączają i wyłączają sektory (`SetSectorStatus`), stan trafia do zapisu. W Ardei na starcie nie ma już mieszkańców z czasu po odbiciu miasta.
- Fix 125: Rozmowy: bezimienny porusza ustami przy swoich kwestiach (animowana głowa `G3_Head_Hero_Hero_Animated_01`, gdy ma wszystkie siatki zwykłej, i jej `_LipSync.xmot`). Mówiące osoby gestykulują: ruchy postaci stojącej z nazwą rozmowy (dialog, talk, gesture), puszczane na przemian przez całą kwestię; lista znalezionych w logu (`talk gestures:`).
- Fix 124: Zadania: wczytywane są paczki `Infos` i `Quests` (bez nich zadania nie miały nazw ani wpisów w dzienniku i nie dało się ich oddać, np. Hamlara u Javiera). Strzałka bohatera na mapie rysowana w obu kierunkach trójkątów i z kropką w środku.
- Fix 123: Dziennik: strzałka bohatera na mapie świata (miejsce i kierunek patrzenia); rogi świata na mapie z szablonu `It_Map_World` (`gCMap_PS`).
- Fix 122: Dziennik: mapa świata gry ze znakami miast (`g3_hud_maps_03`) w ramce po lewej.
- Fix 121: Zadania: wczytywane z plików gry (`*_quest_G3_World_01.quest`: tytuł, rodzaj, cel, nagroda); zaczynają się i kończą rozmowami (komunikaty gry „Nowe zadanie”, „Zadanie wypełnione” z doświadczeniem, „Zadanie nieudane”); zaniesienie wiadomości kończy rozmowa z adresatem (np. Hamlar → Javier), przyniesienie przedmiotów – ich posiadanie. Dziennik na pasku bocznym ekwipunku (pióro): strona zadań gry z zakładkami Bieżące / Udane / Nieudane, listą zadań, zapisem rozmów danego zadania (kto mówił, dzień i godzina rozpoczęcia), dniem i godziną gry z obrazkiem pory dnia, reputacją (jeszcze nie liczoną); mapa świata dojdzie z mapami gry. Stan zadań i dziennik w zapisie gry.
- Fix 120: Kamera rozmowy jak w Gothic 3: przy kwestii płynnie podjeżdża do twarzy mówiącego (ok. 1,6 m, z jego przodu, nad ramieniem słuchacza) – ruch ust (ok. 1 cm) był niewidoczny z 2,5–3 m; przy wyborach wraca do obu postaci i dalej powoli krąży.
- Fix 119: Ruch ust: głowa z kośćmi twarzy znajdowana także po nazwie zwykłej głowy (`G3_Head_Fat_Myrtana_02` → `G3_Head_Fat_Animated_02`, `G3_Head_Hero_Gorn_01` → `G3_Head_Hero_Gorn_Animated_01`), gdy nie ma jej w gniazdach postaci; w logu przy każdej postaci jej głowa i czy rusza ustami, przy kwestii liczba póz ust.
- Fix 118: Ruch ust w rozmowach: postacie budowane z głową z kośćmi twarzy (`G3_Head_…_Animated_…`), w czasie swoich kwestii układają usta według pliku ruchu ust gry (`.xlip`: pozy z `…_LipSync.xmot`, płynnie przechodzące jedna w drugą); bez pliku – ruch ust na czas kwestii.
- Fix 117: Muzyka po wczytaniu: koniec ekranu wczytywania sam daje znać muzyce (wcześniej liczony był czas poza grą, a klatek ekranu wczytywania jest mało), utwory dnia i nocy są dekodowane jeszcze za ekranem wczytywania (bez przycięcia w grze).
- Fix 116: Głosy w rozmowach: wczytywane są też archiwa mowy (`Speech*.pak`; w logu liczba polskich nagrań). Muzyka eksploracji zaczyna się ok. 1,5 s po powrocie do gry z menu lub ekranu wczytywania, a nie po pierwszej przerwie ciszy.
- Fix 115: Rozmowy: postać płynnie obraca się do bohatera; kamera jak w Gothic 3 – powoli krąży wokół obu rozmówców na wysokości głów (nie wchodzi w ściany), po rozmowie wraca za bohatera; okno rozmowy i kwestii większe (80% szerokości ekranu, większa czcionka, wiersze wyborów wygodne do dotknięcia), pięć wyborów naraz, więcej – strzałkami.
- Fix 114: Rozmowy: przycisk akcji przy postaci otwiera rozmowę z dialogów gry (`compiledinfos_G3_World_01.bin`, 4591 rozmów): postać najpierw mówi to, co ma do powiedzenia sama, potem wybory gracza w oknie rozmowy gry (na dole ekranu), kwestie w ramce u góry z imieniem mówiącego, z głosem z plików gry (polski dubbing), dotknięcie przechodzi do następnej kwestii. Warunki rozmów: kolejność i wcześniejsze rozmowy, zdarzenia gry, przedmioty, złoto, etap zadania (przed, rozpoczęcie, w trakcie, oddanie przedmiotów, po wykonaniu). Polecenia: przekazanie przedmiotów i złota, doświadczenie (poziomy i punkty nauki na karcie postaci), zdarzenia gry, zadania, koniec rozmowy. Stan rozmów, zadań i doświadczenia w zapisie gry. Pozostałe polecenia (handel, nauka, plany dnia, walka) czekają na swoje części gry; postać jeszcze nie odwraca się do bohatera. `g3check info` wypisuje rozmowy postaci.
- Fix 113: Ekwipunek większy o ok. 18%: na ekran dopasowane same okna (bez pustego pasa na dole strony, gdzie w grze jest pasek szybkiego wyboru), wyśrodkowane.
- Fix 112: Interfejs z plików gry (`gui.pak`): ekran ekwipunku jak strona ekwipunku Gothic 3 – karta postaci (doświadczenie, atrybuty, ochrona pancerza; wartości startowe do czasu liczenia atrybutów), opis wybranego przedmiotu (nazwa, obrazek, opis kursywą, wartość w złocie) z przyciskami „Na pasek” i „Załóż”, ekwipunek z pięcioma kategoriami gry (Broń, Pancerz, Obiekty magiczne, Żywność i trucizny, Inne), siatką 5 kolumn (przewijaną palcem lub strzałkami), przedmiotami z paska na niebiesko i złotem, pasek boczny stron (pozostałe strony jeszcze nieczynne); układ z `g3.gui.res` na stronie 1024 × 768 w środku ekranu, napisy z tabeli napisów gry. Pasek szybkiego wyboru i paski życia, wytrzymałości i many w ramkach gry. Ekran wczytywania gry (tło z wojownikiem i mapą, slajd w oknie, czerwony pasek). Wybór zapisu jak w grze (tło ze skrzynią, lista z miniaturą chwili zapisu, dniem i godziną gry oraz datą, „Zapisz”/„Wczytaj”, „Usuń”, „Wróć”); licznik dni gry w zapisie. Bez plików `gui.pak` zostaje dotychczasowy wygląd. Opis formatów w docs/formats.md, narzędzie `tools/guires.py`.
- Fix 111: Oczy z odległości: źrenica to kilkadziesiąt tekseli dużego obrazu (u Gorna ok. 40 px na 2048²), więc już z 2–3 m mniejsze poziomy mip rozmywały ją z białkiem i z sąsiednimi fragmentami obrazu (białe oczy, ciemne kąciki); oczy próbkowane teraz o trzy poziomy mip ostrzej. Oczy mieszkańców (`G3_Animation_Head_Eyes_01`) rozpoznawane jak oczy bohatera (przyciemnienie jak w materiale gry); gałki Gorna i innych postaci fabularnych jako osobna część twarzy. Bez przesuwania źrenic u mieszkańców (Fix 109): w danych oczy patrzą już prosto (sprawdzone na Gornie i głowach Myrtana 01, 04, 07).
- Fix 110: Białe oczy z odległości: otwory oczu w twarzy (kanał alfa obrazu twarzy, oczy siedzą za nimi) były wycinane jak liście – z odległością podbijana alfa i rozjaśniany kolor krawędzi zamykały otwory jasnymi plamami; teraz osobny tryb wycinania twarzy (alfa z pełnego obrazu, najwyżej poziom mip niżej, bez rozjaśniania), u bohatera i mieszkańców, także w cieniu.
- Fix 109: Oczy postaci fabularnych (Gorn, Diego, Milten…): ich głowy nie mają osobnej siatki oczu, gałki oczne to dwie małe kule w siatce twarzy (lustrzane, ten sam fragment obrazu twarzy); w pozie spoczynkowej źrenica leżała z boku, więc widać było białe oczy także z bliska. Teraz kule są wykrywane, źrenica przesuwana na przód jak u bohatera, a oczy przyciemnione jak w materiale gry.
- Fix 108: Imiona mieszkańców: nazwa encji (u16 przed jej macierzami) i tekst `FO_<nazwa>` z tabeli napisów (np. „Kowal”, „Buntownik”, „Hamlar”), wyświetlane nad głową postaci przed bohaterem (do 5 m); przycisk akcji pokazuje wtedy ikonę rozmowy, a dotknięcie obraca bohatera do postaci (rozmowy w przygotowaniu). Części postaci rozpoznawane także w punkcie −100,0,100 (wcześniej były brane za osobne osoby, a ich włosy trafiały do sąsiadów); włosy, broda i odmiana twarzy z nazw części, głowa, ciało i ruch z gniazd zapisanych za szkieletem – koniec z męskimi głowami u kobiet i głowami niepasującymi do włosów i brody. `g3check npc` wypisuje postacie z pliku.
- Fix 107: Skórowanie: do 8 kości na wierzchołek zamiast 4 – ciała mają ich do 17, a przy 4 grube ciało (`FatSmith`, Hamlar) traciło przy ramionach do 35% wagi i barki odstawały od rąk jak płaty; teraz najwyżej 6% przy 3 wierzchołkach.
- Fix 106: Włosy, brody i rzęsy z daleka: przezroczyste teksele ich obrazów są jasne, a cieniowanie liści (podbijanie alfy na mniejszych mipmapach, odwracanie czarnej obwódki) zamieniało rzęsy w białe plamy na oczach; teraz osobny tryb wycinania dla kosmyków (próg + 1).
- Fix 105: Aktorzy z dwiema warstwami UV (np. ciało `G3_Hero_Body_NrdWarrior` Gorna): wierzchołek ma 28 bajtów + 8 na warstwę, a nie stałe 36 – zamiast rozsypanych czarnych odłamków; z kilku obrazów materiału (diffuse, normal, specular) wybierany obraz koloru.
- Fix 104: Postacie: obraz odmiany twarzy tylko na samej twarzy (siatka `…_Main_01`), nie na oczach i ustach – koniec z białymi oczami; odmiana dobierana po typie i numerze głowy (`Head_Fat_02_S…` dla `G3_Head_Fat_Myrtana_02`, wcześniej trafiała się odmiana głowy Hero); głowy postaci fabularnych (Gorn, Diego, Milten) bez dodatkowych włosów, brody i odmiany; w encjach świata (sysdyn) zakres postaci bez sięgania po części (cudze włosy i brody); pominięta kopia bohatera zapisana wśród encji świata.
- Fix 103: Włosy zapisane wewnątrz głowy postaci fabularnych (Gorn, Diego, Milten, Lee) i rzęsy wycinane kanałem alfa obrazu (materiały nie mają progu, a obraz włosów to DXT3) – zamiast szarej bryły za głową.
- Fix 102: Włosy i brody mieszkańców: napisy `Hair_Head_<nr>_<grupa>_<styl>_S<kolor>` i `Beard_Head_…` z zakresu postaci (zakres sięga przez jej części zapisane w 0,0,0); siatka z szablonu `HumanBodyParts_FacialStuff_*.tple` albo z nazwy (`G3_Animation_Head_Hair_<grupa>_<nr>_<styl>.xcmsh`), przypięta do kości głowy; kolor z obrazu `…_S<kolor+1>`, kosmyki wycinane kanałem alfa.
- Fix 101: Mieszkańcy: postacie z plików NPC lokacji (*_NPC_*.lrentdat) i z encji całego świata (sysdyn: postacie fabularne) – położenie, model ciała i głowy, odmiana twarzy; budowane do 45 m od bohatera (najwyżej dwie na klatkę), zwalniane od 70 m; stoją i oddychają, co jakiś czas wykonują losową animację bezczynności; do 35 m animowane w każdej klatce. Bohater nie przechodzi przez nich.
- Fix 100: Po ciosie bez dalszej kombinacji bohater płynnie wraca do postawy (0,4 s) zamiast animacji Recover_L, która zaczyna się po lewej stronie, gdzie żaden z ciosów się nie kończy (stąd urwany, dziwny koniec); między ciosami kombinacji przejście 0,18 s.
- Fix 97: Ciosy wyraźniejsze i cięższe: fazy (zamach, uderzenie, powrót, blok) przechodzą jedna w drugą krótko (0,08 s), grane w tempie 0,8 kluczy; kolejny cios kombinacji przerywa powrót dopiero po jego 40%.
- Fix 98: Ekran wczytywania przy nowej grze i wczytaniu zapisu: obraz z gry (slajd z gui.pak) na cały ekran i czerwony pasek postępu; świat wczytuje się za nim (zamiast zatrzymanej klatki). Start aplikacji od razu do menu, świat dociąga się za nim.
- Fix 99: Paski życia, wytrzymałości i many u góry ekranu (do przesunięcia zębatką). Sprint zużywa wytrzymałość (przy zerze się kończy), cios kosztuje 8, odpoczynek ją odnawia; stan pasków w zapisie gry.
- Fix 96: Walka mieczem: przycisk ataku (cios z animacjami gry: zamach, uderzenie z krokiem do przodu o długość z nazwy animacji, powrót; kolejne dotknięcie w trakcie – następny cios kombinacji: z przodu, z lewej, z prawej); gdy miecz jest na plecach, pierwszy dotyk go dobywa. Przycisk parowania: wejście w blok (Parade_Begin), trzymanie pozy, dopóki przycisk jest wciśnięty, i wyjście z bloku (animacje gry; pozy z jednym kluczem są teraz przyjmowane). Ikony z projektu borsuczyna.
- Fix 95: Z bronią w prawej dłoni bohater podnosi przedmioty lewą ręką: ruch sięgania i schylania odbity lustrzanie (cała poza, pary kości Left/Right), płynne przejścia; miecz zostaje w dłoni.
- Fix 93: Broń jednoręczna: „Załóż” / „Zdejmij” w ekwipunku; miecz wisi na plecach (Slot_MeleeBack…), przycisk broni dobywa go i chowa animacjami gry (HoldRight_Begin/End), dłoń chwyta rękojeść w chwili wyliczonej z animacji; z mieczem w dłoni bohater chodzi, biega, skacze i stoi animacjami z bronią (Hero_Stand_None_1H). Zapisywane w grze.
- Fix 94: Nowa gra zaczyna z prostym mieczem w ekwipunku (do czasu odtworzenia początku fabuły).
- Fix 90: Zapis i wczytywanie gry: 5 miejsc (pauza: „Zapisz grę”, „Wczytaj grę”; menu główne: „Wczytaj grę”). Zapisuje położenie bohatera i kamery, godzinę, złoto, ekwipunek, pasek szybkiego wyboru i przedmioty zabrane ze świata (nie wracają po wczytaniu). Plik zapisywany w całości albo wcale; opis miejsca: data, godzina w grze, złoto.
- Fix 91: „Nowa gra” zaczyna od pustego ekwipunku i oddaje światu zabrane przedmioty.
- Fix 88: Ekwipunek: jeden przycisk „Na pasek” (pierwsze wolne miejsce) / „Zdejmij z paska” zamiast dziesięciu małych pól.
- Fix 89: Przycisk przewijania przyspiesza całą rozgrywkę (ruch, animacje, upływ doby); dotknięcie włącza i wyłącza. Tempo w opcjach „Przewijanie”: 1,5×, 2× (domyślnie), 2,5×, 3×.
- Fix 85: Sprint i przyspieszenie czasu włączane i wyłączane dotknięciem (sprint kończy się, gdy bohater stanie); drążek wychylony za krawędź już nie włącza sprintu.
- Fix 86: Pasek szybkiego wyboru na 10 miejsc (1–0) z obrazkami przedmiotów i ich liczbą; w ekwipunku „Na pasek” przypisuje wybrany przedmiot do miejsca (ponowne dotknięcie zdejmuje). Użycie przedmiotów przyjdzie z atrybutami bohatera.
- Fix 87: Zębatka w górnym pasku: edytor układu – każdy przycisk, drążek i pasek można przeciągnąć oraz zmniejszyć lub powiększyć; „Domyślne” przywraca układ, „Gotowe” zapisuje (settings.ini).
- Fix 83: Przyciski z obrazkami (ikony z projektu opengothic-android autorstwa borsuczyna, sprint z forka touch-ui; `assets/icons`, wbudowane w program; źródła w `assets/icons/CREDITS.md`).
- Fix 84: Osobny przycisk sprintu (trzymany), przycisk powolnego chodu (przełącznik, 160 cm/s), przycisk ekwipunku pod zegarem ze złotem pod spodem; czas, tryb kamery i pauza w górnym pasku; akcja przy kciuku obok skoku.
- Fix 82: Podczas podnoszenia bohater naprawdę stoi: drążek i obrót za kamerą czekają do końca ruchu (wcześniej mógł się ślizgać).
- Fix 81: Podnoszenie: bohater obraca się do przedmiotu; z ziemi i nisko (poniżej 60 cm) schyla się całym ciałem (Take), wyżej (stoły, półki) sięga prawą ręką (Reach); przedmiot znika w chwili chwytu; w tym czasie stoi w miejscu.
- Fix 79: Opcja „Przyciski” (małe, średnie, duże, bardzo duże): rozmiar drążka, przycisków, liczników i napisów; domyślnie średnie (mniejsze niż dotąd).
- Fix 80: Przycisk akcji (dłoń) nad przyciskiem biegu, jak w OpenGothic: podnosi przedmiot przed bohaterem, świeci, gdy jest co wziąć; nad przedmiotem tylko jego nazwa.
- Fix 77: Ekran ekwipunku: zakładki (wszystko, broń, pancerz, biżuteria, magia, alchemia, pisma, różne), siatka z obrazkami przedmiotów, opis, ilość, wartość w złocie, sakiewka; przycisk „Ekwipunek” w grze.
- Fix 78: Obrazki przedmiotów rysowane z ich modeli 3D (indeksu ikon z arkuszy gry nie ma w plikach).
- Fix 75: Przedmioty w świecie rozpoznawane po modelu z szablonów gry (Templates.pak); nazwy i opisy po polsku ze Strings.pak.
- Fix 76: Przycisk „Weź” przy przedmiocie przed bohaterem: przedmiot znika ze świata i trafia do ekwipunku, monety do sakiewki.
- Fix 72: Ogniska, kominki, pochodnie i świece z danych lokacji (efekt gCEffect_PS i światło eCStaticPointLight_PS z kolorem z gry).
- Fix 73: Migoczące ciepłe światło od 8 najbliższych ognisk i pochodni; w dzień słabe, nocą pełne.
- Fix 74: Płomienie rysowane na ogniskach, pochodniach i świecach; trzask ognia przy ognisku.
- Fix 69: Dźwięki świata z plików gry: tło dnia i nocy (owady), wiatr, ptaki odzywające się wokół za dnia, nocne ptaki i świerszcze w nocy.
- Fix 70: Kroki bohatera w rytm animacji, zależne od podłoża (ziemia, trawa, piasek, drewno, kamień) i chodu (chód, bieg, sprint).
- Fix 71: Muzyka eksploracji Myrtany w grze (osobna na dzień i noc), z przerwami ciszy; wyłącza ją ta sama opcja co muzykę menu.
- Fix 67: Kolizja ze stołami, ławami i skrzyniami: promienie na kilku wysokościach i po bokach postaci oraz sprawdzanie blatu przed bohaterem.
- Fix 68: Skok: animacja wypełnia cały lot; spadanie i lądowanie tylko przy prawdziwym upadku.
- Fix 65: Bohater patrzy tam, gdzie kamera: drążek w tył to cofanie się, w bok to krok w bok (animacje chodu i biegu w tył i na boki); stojąc obraca się za kamerą z animacją obrotu.
- Fix 66: Skok, spadanie i lądowanie z animacjami gry.
- Fix 63: Bohater ma szkielet i animacje z plików gry: stanie, chód, bieg, sprint (z płynnym przejściem), a po kilku sekundach stania losowe animacje bezczynności; tempo kroków idzie za prędkością.
- Fix 64: Prędkości bohatera jak w grze: 400 cm/s (bieg), 600 cm/s (sprint); delikatne wychylenie drążka to chód.
- Fix 62: Tęczówki bohatera na środku oka (w pozie spoczynkowej oczy patrzyły w bok).
- Fix 61: Oczy bohatera przyciemnione jak w materiale gry (w pełnym świetle wyglądały na puste).
- Fix 60: Oczy bohatera widać przez otwory w twarzy (próg przezroczystości materiału twarzy, gdy głowa ma oczy).
- Fix 59: Czytnik aktorów obsługuje siatki z wieloma podsiatkami (głowa bohatera z szablonu: twarz i oczy).
- Fix 58: Gdy głowy z szablonu nie da się odczytać, wraca poprzednia (bohater bez głowy).
- Fix 57: Głowa bohatera jak w szablonie gry (`Humans_Master_PC_Hero.tple`): `G3_Head_Hero_Hero_01`; poprzednia `G3_Hero_Head_Player` tylko awaryjnie.
- Fix 56: Twarz bohatera bez dziur: kanał alfa obrazu twarzy to nie wycinanie (materiał `_A` ma próg 0,5).
- Fix 55: Biała głowa bohatera: nazwa w siatce to materiał (`…_A.xshmat`), tekstura brana z niego.
- Fix 54: Tekstury bohatera szukane także po początku nazwy; brakujące zapisywane w logu (biała głowa).
- Fix 53: Bohater z plików gry zamiast manekina: ciało i głowa (`G3_Hero_Body_Player`, `G3_Hero_Head_Player` z `_compiledAnimation.pak`) z teksturami; na razie w pozie spoczynkowej (bez animacji). Czytnik siatek aktorów `src/g3/actor.cpp`.
- Fix 52: Muzyka menu milczała: odtwarzanie było uruchamiane od nowa w każdej klatce; teraz tylko przy wejściu do menu i po końcu utworu.
- Fix 51: Menu: cały obraz tytułowy widoczny (po bokach ten sam obraz przyciemniony), większe napisy; muzyka ekranu tytułowego z `Music.pak` w menu (opcja „Muzyka menu”).
- Fix 50: Menu na obrazie tytułowym gry z `gui.pak` (`g3_hud_backgrounds_02.dds`, starsze wydanie: `_01`), dopasowanym do ekranu; pozycje menu na sztandarze. Bez tych plików zostaje zastępczy wygląd.
- Fix 49: Menu gry: menu główne przy starcie (świat powoli obraca się za nim), pauza w grze (przycisk w prawym górnym rogu), opcje zapisywane w settings.ini (zasięg trawy, jakość cieni, długość doby, licznik klatek, czułość kamery), ekran „O projekcie”. Obrazy menu z archiwów gry, gdy zostaną znalezione.
- Fix 48: Pora dnia: słońce wędruje (1 godzina gry na minutę, przycisk zegara przyspiesza), wschód i zachód w ciepłych barwach, noc z księżycem, gwiazdami i ciemniejszymi chmurami; licznik klatek i godzina w lewym górnym rogu. Drzewa: rzadsze, mniejsze karty liści – widać konary i niebo między nimi.
- Fix 47: Woda zna głębokość dna (osobne przejście czytające głębię świata): przy brzegu przejrzysta i turkusowa, pas piany na granicy z lądem, miękka krawędź zamiast ostrych trójkątów piasku, głęboka dalej.
- Fix 46: Drzewa budowane z przepisu SpeedTree (`.spt`): rozmiar, poziomy (pień, konary, gałązki, liście), długość, grubość i kąt gałęzi, ich rozmieszczenie i liczba; liście jako karty z atlasu na gałązkach. Dąb ma niski pień i rozłożyste konary, jodła piętra gałęzi, palma pióropusz liści.
- Fix 45: Start przy stole Hamlara w Ardei, z kierunkiem patrzenia jak w grze; postać ląduje na powierzchni tuż pod punktem startu (lub pod wolną kamerą), a nie na najwyższej (dachy).
- Fix 44: Start gry na placu Ardei, tam gdzie stoją orkowie pierwszej walki (`Orc_GameStartRaider_*`), zamiast w środku wszystkich obiektów wioski.
- Fix 43: Wiatr: trawa, zioła i paprocie oraz liście drzew kołyszą się (fala przechodzi przez łąkę, cienie też się ruszają). Start gry w Ardei, jak w oryginale.
- Fix 42: Chmury bez prostych „szwów” (każda warstwa szumu obrócona); czarne obwódki trawy i liści usunięte (kolor krawędzi odzyskany z przezroczystości).
- Fix 41: Chmury na niebie (przesuwają się) i odbite w wodzie; woda: zmarszczki kilku wielkości, błyski słońca, z góry przejrzysta i zielonkawa przy brzegu, w oddali głęboko niebieska.
- Fix 40: Woda ciemniejsza: łagodniejsze fale i słabsze, przyciemnione odbicie nieba (jasne pasy na jeziorach).
- Fix 39: Cienie od słońca (mapa cieni 2048², 80 × 80 m wokół postaci, rzucają je budynki, skały, drzewa i postać, z wycięciami liści); woda z falami, odbiciem nieba zależnym od kąta patrzenia (Fresnel) i błyskiem słońca.
- Fix 38: Czarne kreski w trawie: słabsze podnoszenie przezroczystości na mniejszych poziomach mip. Narzędzie `tools/probki.py` – wyciąganie próbek z archiwów gry prosto do zipa w Pobranych (Termux na telefonie).
- Fix 37: Tekstury `.ximg` mają poziomy mip zapisane od najmniejszego do największego; dotąd pełny obraz był czytany od początku danych – obraz przesunięty, a mniejsze poziomy były śmieciami. Naprawia kolorowe prostokąty roślin (atlas tekstur) i paski na skałach, budynkach i drzewach z daleka; zioła znów widoczne.
- Fix 36: Postać nie stawała na ziemi: promień szukający gruntu przy starcie kończył się na wysokości punktu startu, więc nie sięgał terenu pod nim.
- Fix 35: Ruch postaci: zatrzymują ją tylko strome ściany (nie zbocza i schody), ślizga się wzdłuż nich, nie blokują jej powierzchnie, w których już stoi; wpisy diagnostyczne chodzenia w logu.
- Fix 34: Sterowanie dotykowe jak w OpenGothic: gałka w lewym dolnym rogu, przyciski skoku, biegu i przełączania chodzenie/latanie; skok (spacja); kolizja budowana tylko w promieniu 35 m – wcześniej przebudowa całego otoczenia przy wczytywaniu komórek zatrzymywała grę.
- Fix 33: Tryb chodzenia: postać (tymczasowa figura) chodzi po terenie i budynkach z kolizją ścian, kamera za plecami; podwójne stuknięcie prawej połowy ekranu (klawisz F) przełącza chodzenie i latanie.
- Fix 32: Woda ciemniejsza i prawie nieprzezroczysta; zioła (atlas tekstur) tymczasowo ukryte.
- Fix 31: Przezroczystość tekstur DXT3/DXT5 brana pod uwagę tylko dla roślin (bruk w Geldern miał dziury), rośliny bez skali UV.
- Fix 30: Roślinność rysowana jako ciemne, pełne prostokąty: wykrywanie przezroczystości tekstur DXT3/DXT5, obowiązkowy test alfa dla roślin oraz oświetlenie roślin jak podłoża (normalna w górę, bez zapieczonego cienia).
- Fix 29: Roślinność komórek świata (`eCVegetation_PS`: trawa, zioła, paprocie, poszycie, gałązki, kamyki – ok. 1 400 na komórkę) rysowana do 60 m od kamery; cieplejsze słońce, żywsze kolory i większy kontrast jak w grze.
- Fix 28: Miękkie oświetlenie (zbocza odwrócone od słońca nie są czarne), uproszczony świat obniżony, żeby nie przebijał przez teren, mapa brudu miast nie jest już brana za drugą teksturę (białe place w Geldern).
- Fix 27: Płynne przejścia terenu: materiały przejściowe mieszają dwie tekstury (np. ziemia leśna → trawa, żwir → trawa) według wagi zapisanej w wierzchołkach (`eCColorSrcVertexColor` + `eCColorSrcBlend`, kanał alpha strumienia typu 4); mapa detali pomijana przy wyborze tekstury.
- Fix 26: Niebo z gradientem (horyzont w kolorze mgły, głęboki błękit w zenicie) i słońcem z poświatą zgodnym z kierunkiem oświetlenia; nakładające się warstwy wody nie prześwitują już trójkątami.
- Fix 25: Gęstsze korony drzew (piętra gałęzi jodeł, więcej mniejszych kęp liści pod różnymi kątami), liście i płoty nie przerzedzają się w oddali.
- Fix 24: Karty liści pokazują pojedyncze kępy liści z atlasu SpeedTree (wykrywane automatycznie w obrazie atlasu), 2–3 rodzaje na drzewo.
- Fix 23: Drzewa zastępcze z prawdziwą korą z pliku `.spt` i koroną z krzyżujących się kart liści (atlas „composite” z `.spt`, z przezroczystością); archiwum `Speedtrees` wczytywane razem z resztą danych.
- Fix 22: Drzewa z komórek świata (`eCSpeedTree_PS`, pliki `.spt`): na razie proste zastępcze drzewa o rozmiarze i kształcie z nazwy gatunku (iglaste, liściaste, palmy, krzewy), bo SpeedTree buduje drzewa proceduralnie.
- Fix 21: Przedmioty, bronie, zbroje i inne obiekty dynamiczne całego świata z `SysDyn_….lrentdat` (ok. 12 000), wczytywane razem z komórkami.

### 0.2.0 – cały świat
- Fix 20: Woda (jeziora, rzeki, wodospady) rysowana jako półprzezroczysta powierzchnia po reszcie świata; brakujące tekstury szare zamiast białych; log wypisuje materiały bez tekstury.
- Fix 19: Wczytywanie świata w trakcie lotu: komórki 10 000 × 10 000 wokół kamery doładowują się po jednej na klatkę, dalekie są zwalniane; obiekty miast i obozów przypisane do komórek; uproszczony świat rysowany tylko poza wczytanym obszarem.

### 0.1.0 – przeglądarka świata
- Fix 18: Skala współrzędnych tekstur z materiału (`eCTexCoordSrcScale`): tekstury terenu i skał nie powtarzają się już co metr.
- Fix 17: Siatki z poziomami szczegółowości `.xlmsh` (m.in. część domów Geldern) – wczytywana jest najdokładniejsza siatka z listy.
- Fix 16: Obiekty wybierane według ich brył otaczających, a nie punktu zaczepienia, żeby duże kafelki terenu nie wypadały z wczytywanego obszaru.
- Fix 15: Wypalone w grze cieniowanie (ambient occlusion z koloru wierzchołków), jaśniejsze i cieplejsze oświetlenie, automatyczne wycinanie przezroczystych tekstur DXT1 (roślinność, sztandary, płoty).
- Fix 14: `build-g3.sh` uruchamia CMake przy każdym budowaniu, żeby projekt gradle zawsze był aktualny (wcześniej APK po `git pull` nie zawierało kodu launchera i aplikacja zamykała się od razu po starcie).
- Fix 13: Launcher w stylu OpenGothic-Android: kafelek gry ze stanem i jednym przyciskiem (dostęp do plików → wybór folderu → Graj), menu ⋮ (zmiana folderu, podgląd logu i raportu awarii, dostęp do plików), własna okładka z `cover.png` w folderze aplikacji. Raporty awarii: `Download/Gothic3-crash.txt` (launcher) i wpis `CRASH` z etapem w `Download/Gothic3-log.txt` (silnik).
- Fix 12: Ekran startowy: prośba o dostęp do plików, wybór folderu z danymi gry (foldery z danymi oznaczone gwiazdką), uruchomienie przeglądarki świata.
- Fix 11: Aplikacja (C++, Tempest, Vulkan): odczyt archiwów `.pak`, sektorów, siatek, materiałów i tekstur bezpośrednio z danych gry; wczytywanie okolic Geldern i uproszczonego terenu na horyzoncie; kamera swobodna (dotyk: lewa połowa ruch, prawa rozglądanie; PC: mysz i W/A/S/D); log w `Download/Gothic3-log.txt`; tryb zrzutu ekranu `G3_SHOT` do testów.
- Fix 10: Budowanie APK w Termuxie skryptem `build-g3.sh` (toolchain z OpenGothic-Android, Tempest w tej samej wersji z poprawkami OpenGothic-Android).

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
