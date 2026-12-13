# Skrypt wystąpienia 14.12.2026 (`slides_14_12.tex`)

Około 15 minut. Każdy punkt to coś, co warto powiedzieć przy danym slajdzie. Nie trzeba czytać
słowo w słowo. Liczby pochodzą z `results/` (v1: `results/v1`, v2: `results/v2`,
v3: `results/benchmark` i `results/extended`).

---

## 1. Tytuł (10 s)

- „Pokażę, co zrobiliśmy od ostatniej prezentacji. Najważniejsze jest porównanie z PySR: jak
  wypadliśmy na początku i co zmieniliśmy, żeby dojść do jego poziomu.”

## 2. Co zrobiliśmy (40 s)

- Przejść krótko przez listę. To jednocześnie plan prezentacji.
- „Najpierw jedna nowa funkcja, czyli szablon wyrażenia. Potem to, jak porównujemy się z PySR.
  Na końcu trzy rundy pomiarów i poprawek.”

## 3. Szablon wyrażenia: po co? (1 min 30 s)

- **Problem:** w fizyce rzadko szukamy wzoru zupełnie od zera. Często znamy część prawa z teorii.
- **Przykład:** w rzucie pionowym z kinematyki wiemy, że wysokość zawiera składnik `v0·t`. Nie
  wiemy, jak dokładnie działa grawitacja.
- **Rozwiązanie:** podajemy szablon `v0·t + f(t)`. Szara część drzewa jest stała. Algorytm
  ewoluuje tylko czerwone poddrzewo `f`.
- **Co to daje** (mówimy, nie ma tego na slajdzie):
  - Szukamy w dużo mniejszej przestrzeni, więc szybciej i pewniej.
  - Wynik zawsze ma postać zgodną z teorią.
  - Możemy zabronić zmiennych w `f`. Tu pozwalamy tylko na `t`, więc algorytm nie może „schować”
    `v0` w złym miejscu.
- **Wynik:** algorytm znalazł `f = −4,905·t²`, czyli dokładnie przyspieszenie ziemskie. Drugi
  przykład: oscylator z szablonem `1,5·cos(f(t))` daje `f = 2t + 0,3`.
- PySR ma to samo pod nazwą `TemplateExpressionSpec`. To było wymaganie z planu na 30.11.

## 4. Jak porównujemy C++ z PySR (1 min 30 s)

- **Warunki:** oba programy dostają te same dane, jeden rdzeń procesora i ten sam limit czasu.
- **Skąd 90 s i 60 s?**
  - 90 s dla prostych praw pochodzi z planu semestru.
  - Trudniejszych zadań jest 270 (135 na system). Przy 90 s pomiar trwałby zbyt długo. Daliśmy
    60 s, bo 93% wszystkich rozwiązań i tak pojawia się w pierwszych 30 s.
  - W obrębie jednego zestawu oba systemy mają zawsze ten sam limit.
- **Dwie miary:**
  - **Odtworzono:** znaleziony wzór daje te same wartości co prawdziwe prawo. Bez szumu
    z dokładnością do zaokrągleń, z szumem w granicach szumu.
  - **Czas do celu:** po ilu sekundach pierwszy raz pojawił się taki wzór.
- **Pojedynek** (prawa strona slajdu). Bierzemy jedno zadanie, na przykład soczewkę bez szumu, i to
  samo ziarno losowe. Uruchamiamy oba systemy i porównujemy:
  1. Jeśli prawo odtworzył tylko jeden, on wygrywa.
  2. Jeśli obaj, wygrywa ten, który był szybszy o co najmniej 10%.
  3. Jeśli żaden, wygrywa ten, którego wzór jest przynajmniej dwa razy dokładniejszy. Inaczej
     jest remis.
- Przykłady w tabeli:
  - przy soczewce C++ był szybszy (0,38 s wobec 0,94 s);
  - przy drganiach tłumionych C++ był dużo szybszy (3,6 s wobec 23,9 s);
  - rezonansu nasz program nie odtworzył, więc wygrywa PySR.
- Liczymy wygrane we wszystkich pojedynkach. **Test znaków** odpowiada na pytanie, czy taki wynik
  mógłby wyjść przypadkiem, gdyby oba systemy były równie dobre:
  - Remisy pomijamy. Gdyby systemy były równie dobre, każdy rozstrzygnięty pojedynek byłby jak
    rzut monetą.
  - **p** to prawdopodobieństwo, że uczciwa moneta da wynik co najmniej tak jednostronny jak nasz,
    w którąkolwiek stronę.
  - **Przykład:** 13 : 5 wygląda na wyraźną wygraną, ale przy 18 rzutach monetą wynik 13 : 5 lub
    bardziej jednostronny zdarza się w 9,6% przypadków (p = 0,096). To za mało, żeby twierdzić, że
    różnica jest prawdziwa.
  - Natomiast 37 : 92 przy 129 rzutach zdarza się raz na milion (p ≈ 10⁻⁶).
  - Przyjmujemy próg 5%: jeśli p < 0,05, różnica jest prawdziwa.

## 5. Zadania testowe (1 min)

- **Trzy proste prawa** z planu semestru: sprężyna, rzut pionowy, oscylator. Bez szumu i z 1%
  szumu, 3 ziarna, czyli 18 zadań.
- Okazało się, że są **za łatwe**: oba systemy rozwiązują je w sekundę. Dlatego dodaliśmy
  **9 trudniejszych praw**, wzorowanych na zbiorze Feynmana, którego używa się w literaturze
  o regresji symbolicznej:
  - od prostych ułamków (gaz, soczewka);
  - przez pierwiastki i sinusy;
  - po drgania tłumione i rezonans, które mają po 4 stałe zależne od siebie.
- Trzy poziomy szumu (0, 1 i 10%) i 5 ziaren, czyli 135 zadań na system.
- **Czym jest „zadanie”:** to jedno prawo z jednym poziomem szumu i jednym ziarnem losowym.
  Algorytm jest losowy, więc to samo prawo uruchamiamy kilka razy z różnymi ziarnami. Sprawdzamy w
  ten sposób, czy znajduje wzór niezawodnie, a nie tylko przy szczęściu.
  - Proste: 3 prawa × 2 poziomy szumu × 3 ziarna = 18 zadań na system.
  - Trudniejsze: 9 × 3 × 5 = 135 zadań na system.
  - „126 ze 135” znaczy, że w 126 uruchomieniach na 135 program znalazł prawidłowy wzór.
- **Co to jest „zbiór Feynmana”?** (jeśli ktoś zapyta)
  - To **Feynman Symbolic Regression Database**: około 100 wzorów z „Feynmana wykładów z fizyki”
    (*The Feynman Lectures on Physics*). Zebrali je Udrescu i Tegmark w 2020 r. do testowania
    metody AI Feynman.
  - Dziś to standardowy test regresji symbolicznej i część benchmarku SRBench, na którym
    porównuje się m.in. PySR. Każdy wzór ma numer rozdziału, np. I.12.2.
  - Wzory są prawdziwymi prawami fizyki, mają 1–9 zmiennych i różną trudność. Dlatego dobrze
    sprawdzają, czy algorytm odkrywa *prawdziwe* zależności, a nie tylko dopasowuje krzywą.
  - Część naszych praw pochodzi wprost z tego zbioru:
    - rozkład Gaussa (I.6.20a);
    - masa relatywistyczna (I.10.7);
    - prawo Coulomba (I.12.2);
    - soczewka (I.27.6);
    - gaz doskonały (I.39.22).
  - Stałe fizyczne podstawiliśmy liczbami, np. c = 1 w masie relatywistycznej, a w prawie
    Coulomba 1/(4πε₀) to 8,99 w wygodnych jednostkach.
  - Pozostałe (energia, zasięg rzutu, drgania tłumione, rezonans) to typowe prawa z mechaniki
    i drgań, dobrane w tym samym stylu, żeby mieć też trudne przypadki: kilka stałych zależnych
    od siebie i zagnieżdżone funkcje.
  - **Po co nam to:** wyniki można porównać z literaturą, a nie tylko z naszymi wymyślonymi
    przykładami.

## 6. Iteracja 1: pierwsze pomiary (1 min)

- **Proste prawa:** remis, oba 18/18. C++ był nawet szybszy, bo PySR ma stały narzut startu.
- **Trudniejsze prawa:** PySR był wyraźnie lepszy.
  - 101 wobec 122 odtworzonych na 135.
  - W pojedynkach 37 do 92. Test znaków daje p = 10⁻⁶, więc to nie przypadek.
- Na wykresie widać, gdzie: soczewka, masa relatywistyczna, drgania tłumione.
- „Zamiast się poddać, sprawdziliśmy, dlaczego przegrywamy.”

## 7. Diagnoza (1 min 30 s)

1. **Za długie wzory.** Zamiast krótkiego, dokładnego wzoru nasz program zwracał długie
   przybliżenie. Prawdziwy wzór soczewki ma 7 elementów, nasz wynik miał 19. Nic w algorytmie nie
   sprawiało, że krótszy wzór był lepszy, więc wzory się rozrastały.
2. **Źle dobrane liczby we wzorze.** Często kształt wzoru był dobry, ale stałe nie. W drganiach
   tłumionych są cztery liczby, które wpływają na siebie nawzajem. My poprawialiśmy je po jednej.
   To jak strojenie starego radia dwoma pokrętłami na zmianę: każde kręcenie psuje to, co
   ustawiło drugie.
3. **Wolne liczenie.** Policzenie wartości wzoru trwało u nas 3 razy dłużej niż w PySR. W tym
   samym czasie sprawdzaliśmy więc mniej wzorów.
4. **Jedna populacja.** Gdy wszystkie wzory w populacji zbiegną do złego przybliżenia, cały
   przebieg jest stracony. PySR prowadzi 31 populacji naraz.
- Punkty 1–3 naprawiamy w iteracji 2, punkt 4 w iteracji 3.

## 8. Iteracja 2: co zmieniliśmy (1 min 30 s)

- Pokazać cykl ewolucji. Pomarańczowe elementy są nowe.
- **Ocena kolumnami:** zmiana w tym, *jak* liczymy wzór (szczegóły na następnym slajdzie).
- **Upraszczanie:** każdy nowy wzór upraszczamy. `2·3` zamieniamy na `6`, `x − x` na `0`. Wzory
  są krótsze, a drzewo nie zbiera „śmieci”.
- **Kara za złożoność:** w turnieju wzór o rozmiarze, którego w populacji jest za dużo, dostaje
  gorszą ocenę. Populacja rozkłada się na różne rozmiary, zamiast puchnąć do maksimum. Tak samo
  robi PySR („adaptive parsimony”).
- **BFGS:** zamiast poprawiać jedną stałą naraz, poprawiamy wszystkie razem. Szczegóły na
  następnym slajdzie.

## 9. Dopasowanie stałych metodą BFGS (1 min 30 s)

- **Nazwa:** BFGS to skrót od nazwisk czterech autorów, którzy niezależnie opublikowali tę metodę
  w 1970 r.: **Broyden, Fletcher, Goldfarb, Shanno**. To metoda „quasi-Newtona”: nie liczy
  krzywizny funkcji błędu wprost, tylko szacuje ją z kolejnych kroków.
- **Zadanie:** kształt wzoru już mamy, np. `a·e^(b·t)·cos(c·t + d)`. Szukamy liczb a, b, c, d,
  przy których błąd jest najmniejszy.
- **Rysunek:** to „mapa” błędu dla dwóch stałych. Poziomice to miejsca o tym samym błędzie,
  a minimum jest w środku. Dolina jest ukośna, bo stałe zależą od siebie: gdy zmienisz jedną,
  najlepsza wartość drugiej też się przesuwa.
- **Stara metoda** (niebieska) zmieniała jedną stałą naraz, więc szła zygzakiem i potrzebowała
  wielu kroków. Przy czterech zależnych stałych często w ogóle nie dochodziła do minimum.
- **BFGS** (pomarańczowa) w trzech krokach:
  1. **Gradient:** lekko zmieniamy każdą stałą i patrzymy, jak zmienia się błąd. Tak poznajemy
     kierunek, w którym błąd spada najszybciej.
  2. **Krzywizna:** z poprzednich kroków metoda uczy się kształtu doliny i poprawia kierunek, żeby
     iść wzdłuż doliny, a nie w poprzek. To jest nazwa „quasi-Newton”.
  3. **Krok:** idziemy w tym kierunku. Jeśli błąd nie spadł, skracamy krok o połowę i próbujemy
     znowu.
- Efekt: zależne od siebie stałe przesuwają się razem, jednym prostym ruchem. Tej samej metody
  używa PySR.

## 10. Jak działa BFGS krok po kroku (1 min 30 s)

- To jest pętla z pięciu kroków, powtarzana, dopóki błąd spada.
  1. **Nachylenie (gradient).** Każdą stałą przesuwamy o maleńką wartość w górę i w dół (h to
     milionowa część stałej) i liczymy błąd. Z różnicy wiemy, czy i jak mocno błąd rośnie, gdy
     stała rośnie. Kosztuje to 2 obliczenia błędu na stałą.
  2. **Kierunek.** Samo nachylenie mówi „w dół”, ale nie uwzględnia, że stałe zależą od siebie.
     Dlatego mnożymy je przez „mapę” H, która opisuje te zależności. Na początku mapa jest pusta,
     więc pierwszy krok idzie po prostu najbardziej stromo w dół.
  3. **Długość kroku.** Próbujemy pełny krok. Jeśli błąd nie spadł wystarczająco, skracamy krok
     o połowę i próbujemy znowu, najwyżej 20 razy.
  4. **Ruch.** Wszystkie stałe zmieniają się jednocześnie. To jest główna różnica wobec starej
     metody.
  5. **Nauka.** Po ruchu patrzymy, o ile zmieniły się stałe i o ile zmieniło się nachylenie.
     Z tych dwóch zmian poprawiamy mapę H. To jest właśnie wzór BFGS. Dzięki temu każdy kolejny
     kierunek jest lepszy.
- **Koniec:** gdy błąd przestaje spadać (poprawa na poziomie zaokrągleń) albo gdy zużyjemy 200
  obliczeń błędu na jeden wzór. Resztę budżetu dostaje stara metoda, która „doszlifowuje” stałe
  po jednej.
- **Intuicja mapy H:** po kilku krokach metoda „wie”, że w drganiach tłumionych przy większej
  częstotliwości faza musi być mniejsza. Następny krok zmienia więc obie razem, wzdłuż doliny
  błędu z poprzedniego slajdu.

## 11. Jak liczymy wzór: wiersz po wierszu czy kolumnami (1 min 30 s)

- Przykład na slajdzie: wzór sprężyny `2,5·x + 0,75`, dane mają 256 wierszy (256 wartości `x`).
  Drzewo wzoru ma 3 węzły: `x`, mnożenie przez 2,5 i dodanie 0,75.
- **v1, wiersz po wierszu** (lewa strona). Bierzemy pierwszy wiersz, `x = −1,2`, przechodzimy całe
  drzewo i dostajemy wynik `−2,25`. Potem drugi wiersz, `x = 0,4`, znowu całe drzewo, i tak 256
  razy. To 768 osobnych kroków. W każdym jest wywołanie funkcji (operator `+` czy `*` był
  ogólnym obiektem funkcji `std::function`) i sprawdzenie, czy wynik jest skończony. Narzut na
  te wywołania był większy niż samo liczenie.
- **v2, kolumna naraz** (prawa strona). Najpierw węzeł `x` daje cały słupek 256 wartości. Potem
  węzeł „razy 2,5” mnoży cały słupek jedną prostą pętlą. Potem „+0,75” dodaje do całego słupka
  jedną pętlą. To tylko 3 pętle.
- **Dlaczego to szybsze:**
  - mniej wywołań funkcji, bo jedno na węzeł zamiast jednego na węzeł i wiersz;
  - procesor wykonuje prostą pętlę wektorowo: instrukcjami SIMD liczy 4 liczby naraz;
  - stałe poddrzewa, np. `2·3`, liczymy raz, a nie 256 razy.
- Wyniki są bit w bit takie same jak w v1. Sprawdzają to testy na 300 losowych wzorach.

## 12. O ile szybciej liczymy wzory (40 s)

- Wykres: czas policzenia jednego wiersza dla trzech wzorów, v1, v2 i PySR.
- v2 jest 2–7 razy szybsze niż v1. Dla `+ − × /` jest szybsze niż Julia w PySR. Przy `cos` jest
  prawie równo, bo czas zabiera sam cosinus.
- W samym wyszukiwaniu daje to 4–7 razy więcej sprawdzonych wzorów na sekundę.

## 13. Jak dobieraliśmy ustawienia (1 min)

- Ważne, żeby nie oszukiwać samych siebie: **nie stroimy ustawień na zadaniach z pomiaru.**
- Używamy osobnych danych „deweloperskich” (inne ziarno danych) i innych ziaren wyszukiwania.
  Każdą konfigurację sprawdzamy na 81–162 próbach po 15 s.
- Tabela pokazuje, jak kolejne zmiany podnosiły wynik: z 48 do 64 na 81.
- Powtórzyliśmy porównanie na innych ziarnach. Nowa konfiguracja wygrała 30 do 13.

## 14. Iteracja 2: wyniki (1 min)

- **Trudniejsze prawa:** 113 zamiast 101 odtworzonych. PySR ma 121.
  - Pojedynki 67 do 58 dla nas, ale p = 0,47, więc to **remis**, bez istotnej różnicy.
  - Soczewka z 8 na 15, masa relatywistyczna z 5 na 11. Tu jesteśmy już lepsi od PySR.
- **Proste prawa:** jesteśmy 5 razy szybsi (0,07 s wobec 0,38 s).
- **Ale rezonans spadł z 12 na 5.** Sprawdziliśmy to: to nie błąd, tylko duży rozrzut. Jedna
  populacja czasem trafia, czasem nie. To prowadzi do iteracji 3.

## 15. Iteracja 3: model wysp (1 min 30 s)

- **Co to jest:** zamiast jednej populacji 64 wzorów mamy 4 niezależne populacje po 32, czyli
  „wyspy”.
  - Każda wyspa ewoluuje osobno, swoim cyklem.
  - Najlepsze wzory wszystkich wysp trafiają do wspólnego hall of fame, czyli listy najlepszych
    wzorów dla każdego rozmiaru.
  - Po każdej iteracji wyspa dostaje kopie kilku z tych wzorów. To jest migracja (zielone
    strzałki).
- **Dlaczego to pomaga:** jeśli jedna wyspa utknie w złym przybliżeniu, pozostałe szukają dalej.
  Gdy któraś znajdzie dobrą strukturę, przez migrację trafia ona do wszystkich.
- To jest dokładnie mechanizm, dzięki któremu PySR jest stabilny: ma 31 wysp po 27 wzorów.

## 16. Ile wysp? (40 s)

- Ten sam budżet czasu, tylko inny podział populacji. Znowu na danych deweloperskich.
- 4 wyspy po 32 dają 145 na 162 wobec 116 dla jednej populacji. W pojedynkach 37 do 7.
- 8 wysp nie daje już więcej, więc wybieramy 4 × 32.

## 17. Iteracja 3: wyniki (1 min)

- **Trudniejsze prawa:** po dodaniu wysp C++ odtworzył **126 ze 135** praw (w v2 113). PySR w tym
  samym pomiarze odtworzył 123.
- **Pojedynki 92 do 36 dla C++**, p = 8·10⁻⁷. Teraz to C++ jest wyraźnie, statystycznie istotnie
  lepszy, i to przy każdym poziomie szumu: 33:10, 30:14, 29:12.
- Na wykresie: rezonans wrócił z 5 do 12, drgania tłumione z 8 do 12. Przy masie relatywistycznej
  (13 wobec 9) i zasięgu rzutu (15 wobec 13) C++ jest lepszy od PySR.
- **Proste prawa:** oba systemy 18/18, w pojedynkach 13:4 dla C++. Przy 18 pojedynkach to granica
  istotności, więc mówimy po prostu „oba bezbłędne”.

## 18. Trzy iteracje i PySR (1 min)

- To jest podsumowanie całej pracy na jednym slajdzie.
- **Lewy wykres:** ile trudniejszych praw odtworzyliśmy: 101, potem 113, potem 126. Przerywana
  linia to PySR. Mierzyliśmy go w każdej rundzie i za każdym razem wychodziło 121–123, czyli PySR
  jest stabilny, a zmieniał się tylko nasz program.
- **Prawy wykres:** pojedynki z PySR.
  - v1: przegrywaliśmy 37 do 92.
  - v2: remis, 67 do 58, różnica nieistotna.
  - v3: wygrywamy 92 do 36.
- Od wyraźnej przegranej do wyraźnej wygranej w trzech krokach, z których każdy wynikał z diagnozy.

## 19. Gdzie który system jest szybszy (1 min)

- Wykres: mediana czasu do celu dla każdego prawa. Oś jest logarytmiczna, więc każda kreska to
  10 razy więcej. Krótszy słupek oznacza szybszy system.
- C++ jest szybszy przy 7 z 9 praw, często kilka razy:
  - gaz: 0,2 s wobec 1,3 s;
  - prawo Coulomba: 0,3 s wobec 1,1 s;
  - zasięg: 3,8 s wobec 10,6 s.
- PySR jest szybszy przy rozkładzie Gaussa (niewielka różnica) i przy rezonansie.
- Gdzie PySR nadal jest lepszy w odtwarzaniu: drgania tłumione (14 wobec 12) i rezonans
  (13 wobec 12). Tam są najbardziej splątane stałe. Uczciwie to pokazujemy.
- Czas liczymy tylko z zadań, w których prawo zostało odtworzone.

## 20. Ile zadań rozwiązanych po t sekundach (1 min)

- **Jak czytać:** na osi poziomej jest czas od startu (logarytmicznie), na pionowej odsetek ze
  135 zadań, które system już rozwiązał. Im wyżej i bardziej w lewo krzywa, tym lepiej.
- **C++ (niebieska)** zaczyna rozwiązywać zadania od pierwszych setnych sekundy.
- **PySR (pomarańczowa)** pierwsze zadanie rozwiązuje dopiero po ok. 0,5 s. To stały koszt
  uruchomienia wyszukiwania w Julii przy każdym wywołaniu, a do tego dochodzi jednorazowe 30 s
  kompilacji przy starcie Pythona.
- Krzywa C++ jest przez cały czas nad krzywą PySR. Po 60 s: C++ 93%, PySR 91%.
- Uwaga: czasy porównujemy tylko w ramach jednej serii, bo w niej oba systemy działały
  jednocześnie, w tych samych warunkach.

## 21. Porządki w kodzie (1 min)

- **Przed:** cała logika siedziała w funkcjach `main` programów, wyszukiwanie było jedną funkcją
  na 300 linii, a operatory były napisami rozsianymi po kodzie.
- **Teraz:**
  - Biblioteka jest podzielona na moduły według odpowiedzialności.
  - `main` tylko czyta argumenty i wywołuje bibliotekę.
  - Wyszukiwanie to klasa `Search`, w której każdy krok algorytmu jest osobną metodą (schemat po
    prawej). Kod czyta się tak samo jak opis algorytmu.
  - Operatory są typem wyliczeniowym `Operator`.
- **Ważne:** porządki niczego nie zmieniły w wynikach. 58 plików wyjściowych jest identycznych
  bajt w bajt z wersją sprzed zmian.

## 22. Pakiet końcowy (40 s)

- Raport w LaTeX zawiera literaturę, metodę, wyniki trzech iteracji, dyskusję i wnioski.
  Tabele są generowane automatycznie z wyników.
- Testy przechodzą w trzech konfiguracjach, w tym z sanitizerami pamięci.
- Wszystkie pomiary można odtworzyć jednym skryptem. Zapisujemy commit, procesor, kompilator
  i sumy kontrolne danych.

## 23. Wnioski (1 min)

- **Co osiągnęliśmy:** wszystkie funkcje z planu, w tym szablon wyrażenia.
  - Na prostych prawach oba systemy są bezbłędne.
  - Na trudniejszych przeszliśmy od przegranej 37:92, przez remis, do wygranej 92:36.
  - Odtworzone prawa: 101 → 113 → 126 na 135, a PySR ma 123.
- **Czego się nauczyliśmy:**
  - Najpierw mierzyć, potem poprawiać. Każda zmiana wynikała z konkretnej diagnozy.
  - Ustawienia dobierać na osobnych danych, żeby nie oszukiwać samych siebie.
  - Najwięcej dały wyspy i szybkie liczenie wzorów.
- **Ograniczenia:**
  - Dane są syntetyczne i liczone na jednej maszynie.
  - Laptop przy długim, pełnym obciążeniu zwalnia z powodu temperatury. Dlatego czasy porównujemy
    tylko w ramach jednej serii, w której oba systemy działały razem.
  - PySR działał w swoich domyślnych ustawieniach (31 wysp). Na innych ustawieniach wynik mógłby
    być inny.

## Możliwe pytania

- **Dlaczego wyniki z budżetem czasu nie są powtarzalne co do bitu?** Liczba iteracji zależy od
  szybkości maszyny. Przy limicie iteracji (bez limitu czasu) przebieg jest powtarzalny, co
  sprawdzają testy.
- **Czy porównanie jest uczciwe, skoro PySR ma 31 wysp?** Tak. Oba systemy mają ten sam czas,
  te same dane i jeden rdzeń. Liczba wysp to część algorytmu, a nie zasobów.
- **Dlaczego wyspy nie były w planie?** Plan zakładał jedną populację. Wyspy dodaliśmy jako
  rozszerzenie, gdy pomiary pokazały, że to główna przyczyna niestabilności.
- **Skąd pewność, że nie dopasowaliśmy ustawień do testu?** Wszystkie ustawienia dobieraliśmy na
  osobnych danych i innych ziarnach (slajd 10).
