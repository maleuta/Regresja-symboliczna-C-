# Regresja symboliczna w C++23

Pakiet końcowy projektu (etapy **19.10–14.12**): dane fizyczne, obliczanie wyrażeń,
wyszukiwanie ewolucyjne z optymalizacją stałych i hall of fame, własne operatory
i funkcje straty, ograniczenia złożoności, szablon wyrażenia z jednym uczonym
poddrzewem i listą dozwolonych zmiennych, narzędzie pomiarowe, 36 uruchomień
porównawczych z PySR oraz raport LaTeX. Odtworzenie wyników opisuje sekcja
[Porównanie z PySR](#porównanie-z-pysr).
Szczegółowy opis kodu i decyzji projektowych (po angielsku):
[docs/project_explanation.md](docs/project_explanation.md).

## Struktura i odpowiedzialności

| Ścieżka | Odpowiedzialność |
|---|---|
| **Biblioteka `sr`** (`include/sr`, `src`) | |
| `dataset.*` | Dane tabelaryczne, walidacja, odczyt i zapis CSV |
| `operators.*` | Wbudowane operatory i straty jako `enum class Operator` / `Loss` z nazwami i arnością |
| `expression.*` | Drzewa wyrażeń, rejestr funkcji, `evaluate`, kolumnowy `Evaluator`, `predict`, `mean_loss` |
| `constraints.*` | Limity rozmiaru, głębokości, argumentów operatorów i wykładnika potęgi |
| `options.*` | `SearchOptions`, kandydaci, interfejs obserwatora, walidacja konfiguracji |
| `variation.*` | Losowe drzewa, mutacje i krzyżowanie w granicach limitów |
| `optimize.*` | Optymalizacja stałych: BFGS i przeszukiwanie współrzędnych |
| `simplify.*` | Zwijanie stałych i proste tożsamości algebraiczne |
| `expression_template.*` | Szablon ze stałą częścią zewnętrzną i jednym uczonym poddrzewem |
| `search.*` | Pętla ewolucji, hall of fame, wybór modelu: `sr::fit` |
| `problems.*` | Prawa fizyczne, zestawy `main`/`extended`, generowanie danych z szumem |
| `text.*` | Parsowanie i formatowanie liczb, JSON, tabele CSV z tekstem |
| **Narzędzia porównania** (`include/sr/benchmark`, `src/benchmark`) | `plan`, `runner` (przebiegi C++, mikropomiar), `scoring` (metryki obu systemów), `report` (tabele) |
| **Programy** (`apps/`) | Cienkie `main`: argumenty → wywołania biblioteki → wydruk |
| `apps/common/cli.*` | Wspólne parsowanie argumentów i obsługa błędów wszystkich programów |
| `apps/search/` | `sr_search`: `main.cpp` (przebieg), `recorder.*` (`progress.csv`, ślad JSON), `report.*` (wydruk, `result.json`) |
| `apps/benchmark/main.cpp` | `sr_benchmark` z poleceniami `plan`, `search`, `eval`, `compare` |
| `apps/microbenchmark.cpp` | `sr_microbenchmark`: czas `evaluate()` i `predict()` dla czterech wzorów |
| `apps/generate_data.cpp`, `example.cpp`, `custom_functions.cpp`, `constraints.cpp`, `template.cpp` | `sr_generate` i programy przykładowe |
| `tests/` | `test_sr.cpp` (dane, wyrażenia, funkcje), `test_search.cpp` (wyszukiwanie i jego części), `test_template.cpp` (parser wyrażeń, szablon, lista zmiennych) |
| `scripts/` | `run_benchmark.sh`, `run_extended.sh` (porównania), `check_clean_build.sh` |
| `results/` | Plany, `environment.txt`, `runs.csv`, `summary.md` (v2; wersja 1 w `results/v1/`); surowe pliki lokalnie |
| `baseline/` | Adapter PySR `run_pysr.py`, samodzielne porównanie `run_benchmark.py` i przypięte zależności Pythona |
| `presentation/`, `report/`, `docs/` | Slajdy i wizualizacje, raport LaTeX z generowanymi tabelami, dokumentacja i harmonogram |

## Przepływ danych

```text
sr_generate ──> CSV (train / validation / test, z szumem i bez)        problems.cpp
                 │
sr_search ──────>│ read_csv ──> Dataset                                 dataset.cpp
                 │ SearchOptions (operatory, limity, strata, ziarno)    options.hpp
                 ▼
          sr::fit(train, validation)                                    search.cpp
            populacja startowa: Variation::random_tree                  variation.cpp
            cykl: turniej ─> mutacja / krzyżowanie ─> simplify ─>       variation.cpp, simplify.cpp
                  ocena (Evaluator, MSE) ─> optymalizacja stałych ─>    expression.cpp, optimize.cpp
                  hall of fame ─> zastąpienie najstarszego
            koniec: front Pareta ─> wybór na walidacji ─> SearchResult
                 │
                 ▼
          predict(test) ─> wydruk, hall_of_fame.csv, result.json       apps/search/report.cpp

Porównanie z PySR (scripts/run_benchmark.sh, run_extended.sh):
  sr_benchmark plan ──> plan.csv ──┬─> sr_benchmark search (C++) ─┐    benchmark/plan.cpp, runner.cpp
                                   └─> baseline/run_pysr.py (PySR) ┴─> summary.csv + predictions.csv
  sr_benchmark compare ──> runs.csv, summary.md, report/generated/*.tex    benchmark/scoring.cpp, report.cpp
```

Biblioteka i generator nie wymagają zewnętrznych zależności C++.

## Budowanie i testy

Wymagane są CMake ≥3.20 i kompilator obsługujący C++23. Sprawdzono GCC 15.2.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j 2
ctest --test-dir build --output-on-failure
build/sr_example
build/sr_generate artifacts/data
build/sr_example artifacts/data/spring_clean_test.csv
build/sr_custom artifacts/data/projectile_noisy_test.csv
build/sr_constraints
build/sr_template
build/sr_microbenchmark --rows 2048 --repeats 200 --output artifacts/benchmark/microbenchmark.csv
build/sr_search
build/sr_search artifacts/data/projectile_clean_{train,validation,test}.csv --iterations 200 --population 100 --output artifacts/search/projectile
```

`sr_example` oblicza **zadany** wzór sprężyny; wzory odkrywa `sr_search`.
Programy zwracają kod 1 i komunikat w przypadku błędu.

Opcjonalne sprawdzenie pamięci (GCC/Clang):

```sh
cmake -S . -B build-sanitize -DCMAKE_BUILD_TYPE=Debug -DSR_SANITIZERS=ON
cmake --build build-sanitize -j 2
ctest --test-dir build-sanitize --output-on-failure
```

LeakSanitizer nie działa pod `ptrace`. W takim środowisku można wykonać testy
poza śledzonym sandboxem albo użyć `ASAN_OPTIONS=detect_leaks=0`, co zachowuje
ASan/UBSan, ale wyłącza kontrolę wycieków. Pełny wariant sprawdzono poza sandboxem.

## Kontrakt CSV i obliczeń

CSV to nagłówek i skończone liczby, bez cudzysłowów i brakujących wartości.
Nazwy mają postać `[A-Za-z_][A-Za-z0-9_]*`, muszą być unikalne; domyślnym
celem jest `y` (może wystąpić w dowolnej kolumnie). Obsługiwane są CRLF,
spacje wokół pól i notacja naukowa. Puste wiersze, NaN/Inf, nadmiarowe kolumny,
błędne liczby oraz brak celu są odrzucane. Zapis umieszcza cel na końcu.

`Expression::constant/variable/unary/binary` budują drzewa o poprawnej arności.
`FunctionRegistry::add_unary/add_binary/add_loss` rejestrują funkcje C++.
`evaluate` oblicza pojedynczy wiersz według nazw zmiennych; `predict` sprawdza
i oblicza cały `Dataset`; `mean_loss` uśrednia nieujemną stratę punktową.
`size` liczy każdy węzeł jako 1, a `depth` przyjmuje głębokość liścia równą 1.
Kod użycia znajduje się w `apps/example.cpp` (operatory standardowe) i
`apps/custom_functions.cpp` (własne `cosh`, `hypot` i strata Huber, również w
wyszukiwaniu). `to_string` zapisuje wzór w notacji prefiksowej, a `parse_expression` odtwarza z niego
identyczne drzewo, np. `parse_expression("+(*(2.5, x), 0.75)")`.

`to_tree()` zwraca tekstowe drzewo z typami węzłów i gałęziami ASCII. Nie wymaga
rejestru funkcji ani danych i nie wykonuje obliczeń. Przykład `build/sr_example`
pokazuje wzór `2.5 * x + 0.75` zbudowany z operatorów `*` i `+`, jego drzewo
oraz błędy MSE i MAE.
Drzewo można wypisać w dowolnym miejscu, również później podczas wyszukiwania:

```cpp
std::cout << formula.to_tree();
```

Dla drzewa odpowiadającego `2.5 * x + 0.75` wynik wygląda tak:

```text
binary: +
|-- binary: *
|   |-- constant: 2.5
|   `-- variable: x
`-- constant: 0.75
```

`unary` oznacza funkcję z jednym argumentem, `binary` z dwoma, `constant` stałą,
a `variable` zmienną. Dzieci funkcji binarnej są wyświetlane w kolejności lewy,
prawy argument. Metoda
wyświetla już istniejący `Expression`; wprowadzanie wzoru jako tekstu wymagałoby parsera.

Standardowe operatory: `+`, `-`, `*`, `/`, `pow`, `sin`, `cos`, `square`, `exp`, `sqrt`, `log`; straty:
`mse`, `mae`. `pow` jest zdefiniowany tylko dla rzeczywistych wyników: `0^e` dla
`e < 0` oraz ujemna podstawa z niecałkowitym wykładnikiem dają `std::domain_error`.
Puste i powtórzone rejestracje są odrzucane. Niepoprawne dane, nazwy lub
rozmiary powodują `std::invalid_argument`; niepoprawna arytmetyka, przepełnienie
i ujemna/nieskończona strata powodują `std::domain_error`. Wyszukiwanie przypisuje
takim kandydatom stratę +∞, więc nie trafiają do hall of fame.

`subtree(i)` i `replaced(i, drzewo)` adresują węzły w kolejności preorder (korzeń
ma indeks 0); edycja zwraca nowe drzewo i nie zmienia oryginału. `constants()` oraz
`with_constants(...)` udostępniają stałe w tej samej kolejności. `predict` kompiluje
drzewo raz do programu postfiksowego i daje te same wyniki co `evaluate`.

## Wyszukiwanie

`sr::fit(train, validation, options, functions)` wykonuje ewolucję na kilku wyspach
(domyślnie 4 × 32 osobniki) ze wspólnym hall of fame: losową inicjalizację drzew
dopuszczalnych, selekcję turniejową z adaptacyjną karą złożoności, sześć mutacji
i krzyżowanie poddrzew, upraszczanie potomków, zastępowanie najstarszego osobnika,
optymalizację stałych (BFGS, z przeszukiwaniem współrzędnych jako uzupełnieniem),
migrację najlepszych wzorów między wyspami oraz hall of fame z najlepszym wzorem dla
każdej złożoności. Kod pętli to klasa `Search` w `src/search.cpp`: `run()` wywołuje
kolejne kroki (`initialize_islands`, `run_iteration`, `cycle`, `migrate`, `finish`). Model jest wybierany na danych
walidacyjnych: najprostszy wzór frontu Pareta o stracie co najwyżej 5% większej
od minimalnej. Dla ustalonego ziarna i bez limitu czasu wynik jest powtarzalny.

```cpp
sr::FunctionRegistry functions;
functions.add_binary("hypot", [](double a, double b) { return std::hypot(a, b); });
sr::SearchOptions options;
options.binary_operators = {"+", "-", "*", "hypot"};  // nazwy z rejestru
options.loss = "mse";
options.populations = 4;                              // wyspy; 1 = jedna populacja
options.population_size = 32;                         // osobników na wyspę
options.iterations = 40;
options.seed = 0;
options.time_limit_seconds = 90;                      // opcjonalnie; także target_loss
options.constraints.max_size = 20;
options.constraints.max_depth = 10;
options.constraints.arguments["pow"] = {3, 1};        // jak PySR constraints={"pow": (3, 1)}
options.constraints.exponent = sr::ExponentLimit{.max_abs_value = 3, .integer_only = true};
const auto result = sr::fit(train, validation, options, functions);
// result.best, result.hall_of_fame, result.population, result.statistics
```

Własne operatory i funkcje straty są przekazywane nazwą, więc pętla wyszukiwania
nie wymaga zmian. Złożoność to liczba węzłów. Ograniczenia obejmują `max_size`,
`max_depth`, maksymalny rozmiar każdego argumentu operatora oraz wykładnik potęgi
(stała, `|e| ≤ k`, opcjonalnie całkowita). Losowe drzewa są budowane w granicach
limitów, a wynik każdej mutacji i krzyżowania jest sprawdzany przez `violation()`;
niedopuszczalna propozycja jest odrzucana i losowana ponownie. Niepoprawna
konfiguracja (nieznany operator, zła arność, limit dla operatora spoza zbioru
itp.) powoduje `std::invalid_argument` przed startem.

`sr_search --help` opisuje opcje programu. `--output DIR` zapisuje
`hall_of_fame.csv`, `progress.csv` (najlepsza strata po każdej iteracji) oraz
`result.json` z konfiguracją, statystykami, wzorem i błędami (nazwy pól zgodne
z adapterem PySR). `--trace PLIK` zapisuje przebieg w JSON dla wizualizacji.
`options.observer` pozwala obserwować każdy cykl i każdą iterację bez wpływu
na wynik.

## Szablon wyrażenia i dozwolone zmienne

`options.expression_template` ustala zewnętrzną strukturę wzoru z jednym uczonym
poddrzewem, jak `TemplateExpressionSpec` w PySR z jednym podwyrażeniem. Zmienna
zastępcza (domyślnie `f`) może wystąpić w szablonie wiele razy i zawsze oznacza
to samo poddrzewo. Ewoluuje wyłącznie `f`: operatory, `options.variables` (jawna
lista dozwolonych zmiennych) i ograniczenia złożoności dotyczą tylko jego, a część
zewnętrzna i jej stałe pozostają niezmienione. Wyniki zawierają pełne wzory;
`ExpressionTemplate::match` odzyskuje z nich uczone poddrzewo.

```cpp
using E = sr::Expression;
options.expression_template = sr::ExpressionTemplate{
    E::binary("+", E::binary("*", E::variable("v0"), E::variable("t")), E::variable("f"))};
options.variables = {"t"};          // f(t): v0 nie jest dozwolone w uczonym poddrzewie
const auto result = sr::fit(train, validation, options, functions);
const auto f = options.expression_template->match(result.best.expression);  // -4.905*t*t
```

`build/sr_template` pokazuje ten szablon dla ruchu pionowego oraz `1.5*cos(f(t))`
dla oscylatora i sprawdza niezmienniki na wszystkich wynikach. Szablon z nieznaną
zmienną, niezarejestrowanym operatorem lub bez zmiennej zastępczej jest odrzucany
przed startem.

## Prezentacja i wizualizacja

Katalog `presentation/` zawiera slajdy Beamer (`slides.tex`), wizualizację
przebiegu wyszukiwania (`visualizer.html`, działa offline po otwarciu pliku
w przeglądarce), mapę całego procesu krok po kroku (`pipeline.html`), dane
z rzeczywistych uruchomień (`traces.js`, `data/`) oraz
scenariusz pokazu z poleceniami (`presentation/README.md`). Dane odtwarza
`presentation/make_traces.sh`; slajdy kompiluje:

```sh
XDG_CACHE_HOME="$PWD/.cache" .tools/tectonic/tectonic --untrusted -o artifacts/presentation presentation/slides.tex
```

## Porównanie z PySR

### Środowisko PySR

Wymagany Python 3.12 i dostęp do internetu przy pierwszej instalacji. `uv`
służy wyłącznie do przygotowania lokalnego środowiska:

```sh
UV_CACHE_DIR=.cache/uv uv venv --python 3.12 .venv
UV_CACHE_DIR=.cache/uv uv pip sync --python .venv/bin/python baseline/requirements.lock
build/sr_generate artifacts/data
.venv/bin/python baseline/run_pysr.py --problem spring --variant clean   # próba środowiska
```

Adapter zapisuje Julię i jej zależności w `.tools/`, ustawia jeden wątek i Float64.
Próba (`artifacts/pysr-pilot/`) sprawdza tylko środowisko i eksport wyniku.

### Protokół

3 zależności × 2 warianty × 3 ziarna × 2 systemy = **36 uruchomień po 90 s**.
`sr_benchmark plan` zapisuje zamrożoną listę uruchomień `results/benchmark/plan.csv`,
którą czytają oba systemy: budżet, ziarno, operatory (`+ - * /`, dla oscylatora
także `cos`), `maxsize` 20, `maxdepth` 8 i stratę docelową. Pozostałe parametry
mają wartości domyślne każdego systemu (PySR: 31 populacji po 27 osobników,
tryb `serial`, `deterministic=True`; C++ v3/v4: 4 wyspy × 32 osobniki, v1/v2: jedna
populacja 64 osobników).

- Każde uruchomienie wykorzystuje cały budżet 90 s; oba procesy są przypięte
  do jednego logicznego CPU (`taskset`), Julia i BLAS mają jeden wątek.
- **Czas do celu**: chwila, w której najlepsza strata treningowa po raz pierwszy
  spadła do straty docelowej (`1e-10·Var(y)` bez szumu, `1,5·σ²` z szumem).
  C++ mierzy go obserwatorem, PySR funkcją `early_stop_condition`, która zapisuje
  czas i zawsze zwraca `false`. Oba czasy liczone od wywołania `fit`.
- Import Pythona/Julii i kompilacja JIT (rozgrzewka na osobnym modelu) są
  mierzone osobno i nie wchodzą do czasu wyszukiwania.
- Wybór wzoru jest jednakowy: najprostszy wpis frontu Pareta o MSE walidacyjnym
  ≤ 1,05·minimum. Oba systemy zapisują `summary.csv` o tych samych kolumnach
  i predykcje na zbiorze testowym; **wszystkie metryki liczy ten sam kod C++**
  (`sr_benchmark compare`): MSE testowe, NMSE względem danych bez szumu
  (odtworzenie: NMSE ≤ 1e-5 + 0,1·σ²/Var(y), czyli 1e-5 bez szumu), złożoność,
  czas do celu (mediana wśród uruchomień, które odtworzyły zależność).
- Nieudane uruchomienia są zapisywane ze statusem i komunikatem, nie pomijane.

### Wyniki (13–14.12.2026): cztery iteracje

| | v1 | v2 | v3 | v4 (wersja bieżąca) |
|---|---|---|---|---|
| Zestaw podstawowy (3 prawa, 18 zadań): C++ / PySR | 18 / 18 | 18 / 18 | 18 / 18 | 18 / 18 |
| Zestaw rozszerzony (9 praw, 135 zadań): C++ | 101 | 113 | 126 | **130** |
| Zestaw rozszerzony: PySR | 122 | 121 | 123 | 125 |
| Pojedynki C++ : PySR (test znaków *p*) | 37 : 92 (1e-6) | 67 : 58 (0,47) | 92 : 36 (8e-7) | **119 : 14 (6e-22)** |
| Mediana czasu do celu C++ / PySR [s] | 4,29 / 2,14 | 2,56 / 1,71 | 1,83 / 1,91 | **0,63** / 1,82 |

- **v1:** jedna populacja i przeszukiwanie współrzędnych.
- **v2:** obliczanie kolumnami, upraszczanie, adaptacyjna kara złożoności i BFGS.
- **v3:** model wysp (4 × 32).
- **v4:** poprawki wskazane przez profil `perf` (sprawdzanie inf/NaN w tej samej pętli co
  obliczenie, kompilacja drzewa raz na optymalizację stałych, wektorowe `sin`/`cos`/`exp`/`log`
  z glibc libmvec): jedna ocena funkcji straty 6,1 → 2,0 µs, 2,6–4,0 razy więcej ocen na
  sekundę. Algorytm wyszukiwania bez zmian.

Ustawienia dobierano na osobnych danych deweloperskich. Wyniki: `results/v1`, `results/v2`,
`results/v3` oraz `results/benchmark` i `results/extended` (v4); profile: `results/profile`.
Opis i dyskusja: raport i slajdy `presentation/slides_14_12.tex`.

Czasy porównujemy tylko w obrębie jednej serii, bo laptop zwalnia przy długim pełnym
obciążeniu.

### Wykresy

Wykresy raportu i slajdów to te same pliki PDF w `report/figures/`. Rysuje je matplotlib
w osobnym środowisku (nie w środowisku PySR) z wyników w `results/`: `runs.csv`, `ecdf.csv`,
`head_to_head.csv`, mikropomiary oraz `results/dev/` z doboru ustawień.

```sh
UV_CACHE_DIR=.cache/uv uv venv --python 3.12 .venv-plots
UV_CACHE_DIR=.cache/uv uv pip sync --python .venv-plots/bin/python scripts/plots/requirements.lock
.venv-plots/bin/python scripts/plots/make_figures.py
```

### Profilowanie (iteracja 4)

Profil procesora zbiera `perf` (stos wywołań, ok. 1000 próbek/s) dla 9 praw zestawu
rozszerzonego po 5 s na jednym rdzeniu; wynik w postaci stosów (`results/profile/*.folded`)
rysuje `make_figures.py` jako obrócony flame graph. Liczbę ocen funkcji straty na sekundę
dla kilku wersji programu (naprzemiennie) mierzy `throughput.sh`.

```sh
sudo sysctl kernel.perf_event_paranoid=2   # Ubuntu domyślnie 4; do restartu
scripts/profile/profile.sh v4               # build-profile/, results/profile/v4.folded
scripts/profile/throughput.sh results/profile/throughput.csv 2 v4=build-release/sr_benchmark \
    v4-scalar=build-release/sr_benchmark,vector_math=0
```

`--set vector_math=0` wyłącza libmvec (skalarne libm, wyniki identyczne z obliczaniem
wiersz po wierszu).

### Odtworzenie wyników

```sh
scripts/run_benchmark.sh                 # ok. 65 min; BUDGET=90 CPU=2 OUT=results/benchmark
```

Skrypt buduje wersję Release, generuje dane, zapisuje plan i `environment.txt`
(commit, CPU, kompilator, SHA-256 danych), wykonuje mikropomiar obliczania wyrażeń
i 36 uruchomień, a na końcu `sr_benchmark compare`, które tworzy
`results/benchmark/runs.csv`, `summary.md` oraz tabele `report/generated/*.tex`.
Pojedyncze uruchomienie: `build-release/sr_benchmark search PLAN DANE WYJŚCIE --only spring_clean_s0`
albo `run_pysr.py --plan PLAN --only spring_clean_s0`.

Kompilację i testy zatwierdzonej wersji w czystym katalogu sprawdza:

```sh
scripts/check_clean_build.sh
```

## Raport

`report/report.tex` to końcowy raport w formie artykułu: przegląd literatury, cel
i zakres, metoda, dane i protokół, wyniki 36 uruchomień, dyskusja, wnioski oraz
instrukcja odtworzenia. Tabele wyników są wczytywane z `report/generated/`,
które tworzy `sr_benchmark compare`, więc liczby w raporcie pochodzą wprost
z `results/benchmark/`.
Do kompilacji poza edytorem dostępny jest lokalny
[Tectonic 0.17.0](https://github.com/tectonic-typesetting/tectonic/releases/tag/tectonic%400.17.0)
w `.tools/tectonic/tectonic`. Plik binarny pochodzi z oficjalnego wydania
`x86_64-unknown-linux-musl`; jego SHA-256 zweryfikowano względem metadanych wydania.

```sh
mkdir -p artifacts/report
XDG_CACHE_HOME="$PWD/.cache" .tools/tectonic/tectonic --untrusted --keep-logs -o artifacts/report report/report.tex
```

Wynik to `artifacts/report/report.pdf`; log kompilacji znajduje się w tym samym
katalogu. Przy pierwszym uruchomieniu pobierane są pakiety TeX, przechowywane
w `.cache/`. Kompilator, pakiety i wygenerowane pliki nie są zapisywane w Git.
Kompilację raportu i poprawność polskich znaków potwierdzono.
Po pobraniu pakietów działa również kompilacja offline z opcją `--only-cached`.

Dokumentacja źródłowa: [PySR API](https://pysr.ai/v2.6.0/api),
[PySR / SymbolicRegression.jl](https://github.com/astroautomata/PySR).
