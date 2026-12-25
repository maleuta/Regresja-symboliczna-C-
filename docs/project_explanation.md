# Project explanation: symbolic regression in C++23

This document explains how the implementation works and why it is built this way.
It is meant for the authors, the supervisor and anyone continuing the project. It
complements the user-facing [README.md](../README.md) (Polish), the schedule in
[SEMESTER_PLAN.md](SEMESTER_PLAN.md) and the article draft in
[report/report.tex](../report/report.tex). Code fragments are quoted from the sources;
when they differ, the sources win.

Last updated: 13.12.2026 (final package for the 14.12 milestone).

---

## 1. Status against the semester plan

| Date | Milestone | State | Where | 
|---|---|---|---|
| 19.10 | C++23/CMake project, PySR pilot, data specification, report outline | done | `CMakeLists.txt`, `baseline/`, `data/SPEC.md`, `report/` |
| 26.10 | Expression trees, CSV, evaluation, operator/loss registry | done | `expression.*`, `dataset.*` |
| 09.11 | Evolutionary search: initialization, tournament, mutation, crossover, configuration, stopping rules, saved best formula | done (implemented for 23.11) | `search.*`, `apps/search.cpp` |
| 16.11 | MVP: coordinate-search constant optimization, best candidate per complexity, fit + predict, reproducible test | done (implemented for 23.11) | `optimize_constants`, hall of fame, `sr_search` |
| 23.11 | Custom operators and loss without changing the search loop; size, depth, argument and exponent limits; boundary tests; search produces only admissible candidates; presentation with visualizer | done | `constraints.*`, `Variation`, `apps/custom_functions.cpp`, `apps/constraints.cpp`, `tests/test_search.cpp` |
| 30.11 | Fixed template with one learned subtree; explicit variable lists; benchmarking tool; freeze | done (implemented for 14.12) | `ExpressionTemplate`, `apps/template.cpp`, `apps/benchmark.cpp`, `baseline/run_pysr.py`, `results/benchmark/plan.csv` |
| 07.12 | 36 comparison runs, evaluation microbenchmark, comparison table, results and discussion draft | done (implemented for 14.12) | `scripts/run_benchmark.sh`, `results/benchmark/`, section 9 |
| 14.12 | Final LaTeX report with conclusions and reproduction guide; clean-directory build; demo check | done | `report/report.tex`, `scripts/check_clean_build.sh` |

The 09.11 and 16.11 milestones were not implemented on time. The 23.11
milestone depends on a working search loop, because it requires showing that
custom operators are used and limits are respected *by the search*. So all three
were implemented together. The same happened with 30.11 and 07.12: they were
implemented together with the 14.12 final package, in that order (template →
benchmark tool → frozen plan → 36 runs → report).

---

## 2. Repository map

```
include/sr/dataset.hpp      src/dataset.cpp       Dataset, CSV read/write, validation
include/sr/operators.hpp    src/operators.cpp     enum class Operator / Loss: built-in names and arity
include/sr/expression.hpp   src/expression.cpp    Expression tree, FunctionRegistry, evaluate, Evaluator, predict, loss
include/sr/constraints.hpp  src/constraints.cpp   complexity limits and the violation() checker
include/sr/options.hpp      src/options.cpp       SearchOptions, Candidate, observer interface, validate()
include/sr/variation.hpp    src/variation.cpp     random trees, mutations, crossover
include/sr/optimize.hpp     src/optimize.cpp      constant optimization (BFGS, coordinate search)
include/sr/simplify.hpp     src/simplify.cpp      constant folding and identities
include/sr/expression_template.hpp  src/expression_template.cpp   fixed template with one learned subtree
include/sr/search.hpp       src/search.cpp        evolution loop, hall of fame, model selection: fit()
                            src/search_detail.hpp random and validation helpers shared by the search sources
include/sr/problems.hpp     src/problems.cpp      physical laws, suites (main/extended), dataset writing
include/sr/text.hpp         src/text.cpp          number parsing/formatting, JSON strings, CSV text tables
include/sr/benchmark/*.hpp  src/benchmark/*.cpp   library sr_benchmark_tools: plan, runner, scoring, report
apps/common/cli.*                                 library sr_cli: argument parsing and error handling
apps/generate_data.cpp      sr_generate           write the datasets of a suite + manifest
apps/example.cpp            sr_example            evaluate a given spring formula
apps/custom_functions.cpp   sr_custom             custom cosh/hypot/Huber, also inside the search
apps/constraints.cpp        sr_constraints        rule checks + constrained search demo
apps/template.cpp           sr_template           fixed template with one learned subtree
apps/microbenchmark.cpp     sr_microbenchmark     evaluate() vs predict() on four formulas
apps/search/                sr_search             main.cpp (pipeline), recorder.* (progress, trace), report.*
apps/benchmark/main.cpp     sr_benchmark          plan | search | eval | compare, all logic in sr_benchmark_tools
tests/test_sr.cpp           sr_tests              CSV, data, expression, custom function, loss
tests/test_search.cpp       sr_search_tests       editing, pow, constraints, variation, optimizer, search, template
tests/test_template.cpp     sr_template_tests     parser, template validation and search, allowed variables
tests/test_util.hpp                               check / near / throws helpers
scripts/                                          run_benchmark.sh, run_extended.sh, check_clean_build.sh
scripts/profile/                                  profile.sh (perf → folded stacks), fold.py, throughput.sh
scripts/plots/make_figures.py                     matplotlib figures shared by the report and the slides
results/                                          benchmark/ and extended/: v4 (current); v1/, v2/, v3/: older
                                                  iterations; profile/: perf stacks and throughput.csv
baseline/run_pysr.py                              PySR pilot and benchmark runs (Python is used only for PySR)
baseline/run_benchmark.py                         standalone 36-run comparison (sr_search vs PySR with one population);
                                                  not the source of the results in section 9
presentation/                                     slides, visualizer, traces, speaker script (section 10)
```

Dependencies only go downward: programs → `sr_benchmark_tools` → `sr` (search → variation,
optimize, simplify, template → options → constraints → expression → operators, dataset).
`main` functions only parse arguments, call the library and print; the data flow is drawn
in the README ("Przepływ danych").

The library has no third-party C++ dependencies.

---

## 3. Data (`Dataset`)

```cpp
struct Dataset {
    std::vector<std::string> feature_names;
    std::vector<std::vector<double>> inputs;   // row-major, inputs[row][feature]
    std::vector<double> targets;
    std::string target_name = "y";
    void validate() const;                     // names, widths, finiteness
};
```

Variables are bound to columns **by name**, never by position. A formula found on
one CSV can then be evaluated on another CSV whose columns are in a different
order. `validate()` is the single gate for data correctness: every public function
that consumes a `Dataset` calls it. The CSV contract is described in the README;
the data generation protocol is in `data/SPEC.md`.

---

## 4. Expressions

### 4.1 Representation

```cpp
class Expression {
    Kind kind_;                         // constant, variable, unary, binary
    double value_;                      // constant value
    std::string name_;                  // variable or operator name
    std::vector<Expression> children_;  // 0, 1 or 2 subtrees
};
```

* **Value semantics.** Children are stored by value, so copying a tree produces a
  fully independent tree. Evolution copies trees all the time (offspring, hall of
  fame, crossover donors), and value semantics rules out aliasing bugs: an edit of
  the child can never change the parent stored in the population.
* **Factories enforce arity.** The constructor is private. `constant`,
  `variable`, `unary` and `binary` are the only ways to build a node, so a node
  always has the right number of children. `constant()` rejects NaN/Inf.
* **Operators are names.** A node stores only the operator name. The function is
  looked up in a `FunctionRegistry` at evaluation time. This is what makes custom
  operators work in the search without changing it (section 6.1).

Alternatives considered: a flat array (postfix) representation would be faster to
copy and evaluate, but much harder to edit and to explain. Shared pointers would
make copies cheap but bring aliasing. For trees of at most ~20 nodes, deep copies
are cheap enough.

**Text form.** `to_string()` writes prefix notation, and `parse_expression()` reads it back into
an identical tree. A name followed by `(` is an operator with one or two arguments; malformed
text throws `invalid_argument` with the position.

### 4.2 Preorder addressing and immutable edits

Mutations and crossover must pick "a random node" and replace it. Nodes are
numbered in **preorder**: the root is 0, then the whole left subtree, then the
right subtree. For `+(*(2.5, x), 0.75)` the indices are `0:+ 1:* 2:2.5 3:x 4:0.75`.

```cpp
const Expression& subtree(std::size_t index) const;           // read node i
Expression replaced(std::size_t index, Expression replacement) const;  // copy with node i swapped
```

`subtree` walks down. At each node it skips whole children by their `size()` until
the index falls inside one of them:

```cpp
while (index != 0) {
    --index;  // step from the current node into its first child
    for (const auto& child : node->children_) {
        const std::size_t child_size = child.size();
        if (index < child_size) { node = &child; break; }
        index -= child_size;
    }
}
```

`replaced` does the same walk recursively on a copy. **Trees are never modified in
place.** Every edit returns a new tree and the original stays valid. That is why a
parent can safely remain in the population while its offspring are built.
Both operations cost O(n · depth), which is negligible for n ≤ 20.

`constants()` lists constant values in preorder. `with_constants(values)` rebuilds
the tree with new values in the same order and throws if the count differs. The
constant optimizer works on this flat vector (section 6.6).

### 4.3 Evaluation: reference interpreter and column-wise `Evaluator`

`evaluate(expression, functions, names, values)` is a straightforward recursive
interpreter for one row. It checks the variable names (no duplicates, finite values)
on every call, which makes it the readable **reference implementation**.

`Evaluator` is the hot path of the search (iteration 2 onwards, tuned in iteration 4):

* The dataset is transposed once into columns.
* `compile(expression)` turns the tree into a postfix program, resolving every operator
  (`enum class Op`, built-ins without `std::function`) and variable once.
* `run()` executes the program node by node; each node computes a **whole column** in one
  loop over reused buffers. Subtrees without variables are folded to scalars.
* `run(constants)` executes the same compiled program with replaced constants, in the order
  of `Expression::constants()` (leaves keep their left-to-right order in postfix). Constant
  optimization uses it through `optimize_constant_values`, so a trial no longer copies the
  tree (the v3 profile spent ~17% there).
* inf/NaN is detected in the loop that writes a column, as an int flag
  `bad |= !(|x| <= DBL_MAX)` (vectorized by GCC; the v3 version was a separate, scalar pass:
  ~19% of the time).
* `sin`, `cos`, `exp`, `log` use glibc **libmvec** (`_ZGVdN4v_*`, four doubles per AVX2
  call, at most 4 ulp) when CMake finds it and the CPU has AVX2. `use_vector_math(false)`
  (or `--set vector_math=0` in `sr_benchmark`) switches back to scalar libm.
* `predict(expression)` = `compile` + `run`.

Tests: `predict_matches_evaluate_tests` (scalar mode) checks on 300 random trees that the
column-wise path gives values identical to `evaluate` and fails on the same inputs;
`vector_math_tests` checks libmvec against libm (≤ 4 ulp) and `run(constants)` against
rebuilding the tree; `constant_optimization_tests` checks that `optimize_constant_values`
and `optimize_constants` agree exactly.

### 4.4 Errors and undefined arithmetic

Two exception types have two different meanings:

* `std::invalid_argument`: the **program** is wrong (unknown operator or variable,
  wrong arity, bad data, duplicate registration, bad options). These are bugs or
  configuration errors and must never be silently ignored.
* `std::domain_error`: the **arithmetic** is undefined for this input (division
  by zero, NaN/Inf result, overflow, negative or nonfinite loss). For a candidate
  formula this is normal. The search catches only this type and gives the
  candidate a loss of +∞, as PySR does.

Every operator result passes through `finite()`, so a custom operator that returns
Inf/NaN is handled the same way as a built-in one.

### 4.5 Function registry and `pow`

`FunctionRegistry` maps names to `std::function` objects. Built-ins:
binary `+ - * / pow`, unary `sin cos square exp sqrt log`, losses `mse mae`.
`exp`, `sqrt` and `log` were added for the extended benchmark (13.12); overflow, a
negative square root and a nonpositive logarithm give nonfinite results and so a
`domain_error`, as PySR gives NaN and an infinite loss.
`add_unary/add_binary/add_loss` add user functions and reject empty names, empty
functions and duplicates.

`pow` is defined only where the real power exists:

```cpp
add_binary("pow", [](double base, double exponent) {
    if (base == 0 && exponent < 0) throw std::domain_error("Zero raised to a negative power");
    if (base < 0 && std::trunc(exponent) != exponent)
        throw std::domain_error("Negative base raised to a non-integer power");
    return std::pow(base, exponent);
});
```

Overflow, e.g. `pow(10, 400)`, is caught by `finite()`. Defining `pow` without
"protected" fallbacks such as `|base|^e` keeps the found formulas physically
honest: a formula that only works because of a hidden absolute value is rejected.

---

## 5. Constraints (`constraints.hpp`)

**Complexity** is the node count `Expression::size()`, which is PySR's default
(every operator, variable and constant costs 1). Depth counts a leaf as 1.

```cpp
struct ArgumentLimit {                 // PySR: constraints={"pow": (-1, 1)}
    std::optional<std::size_t> first;  // nullopt = unlimited
    std::optional<std::size_t> second; // unary operators use only `first`
};

struct ExponentLimit {
    std::string operator_name = "pow";
    double max_abs_value = 3;   // |e| <= bound for constant exponents
    bool constant_only = true;  // exponent must be a constant leaf
    bool integer_only = false;  // constant exponent must be whole
};

struct Constraints {
    std::size_t max_size = 20;  // PySR maxsize
    std::size_t max_depth = 10; // PySR maxdepth
    std::unordered_map<std::string, ArgumentLimit> arguments;
    std::optional<ExponentLimit> exponent;
};
```

The "bounded power exponent" from the plan has two layers:
1. *Structural*: an argument limit `{"pow": {3, 1}}` limits the base to size 3 and
   the exponent to size 1 (a constant or a variable), exactly like PySR.
2. *Value*: `ExponentLimit` additionally bounds the exponent's value and can
   require an integer or a constant. PySR has no direct equivalent, but it is the
   natural reading of "complexity of power exponents" in the task statement.
   `t^7.3` is rarely physical, while `t^2` or `r^-2` are.

`violation(expression, constraints)` returns `std::optional<std::string>`: no value
means admissible, otherwise a human-readable reason, for example
`"exponent 2.5 of pow must be an integer"` or `"argument 1 of cos has size 5 > 3"`.
It checks size, then depth, then each node in preorder. A message instead of a
`bool` makes tests and demos self-explanatory and costs nothing on the success
path. `satisfies()` is the boolean shortcut.

`Constraints::validate()` rejects meaningless settings: zero sizes or depths, an
argument limit of 0 (an argument always has at least one node), and a negative or
NaN exponent bound.

---

## 6. Search (`options`, `variation`, `optimize`, `simplify`, `search`)

### 6.1 Overview

The search is **regularized evolution** (Real et al., also the core of PySR/SymbolicRegression.jl)
on several islands that share one hall of fame, with constant optimization:

```
validate options; every island <- population_size random admissible trees; record in hall of fame
repeat `iterations` times:                              # Search::run_iteration
    for every island:
        repeat population_size times:                   # Search::cycle, one offspring
            stop if time limit reached
            parent <- tournament(island)                # score: loss * exp(10 * share of its size)
            child  <- crossover(parent, tournament(island))  with prob. crossover_probability
                      mutate(parent)                         otherwise
                      (retry up to max_attempts until admissible, else copy parent)
            simplify child (constant folding, x-x, x/x, x*1, x+0)
            evaluate child (undefined arithmetic -> +inf)
            with prob. optimize_probability: optimize constants of child (BFGS)
            record child in hall of fame
            replace the OLDEST member of the island by child
            stop if best train loss <= target_loss
        migration: migration_fraction of the island <- copies of random Pareto-front entries
    refine constants of hall-of-fame entries that have not converged
Pareto front <- hall of fame without dominated entries
model <- simplest front entry whose (validation) loss is within tolerance of the best
```

The code follows this outline one-to-one: `src/search.cpp` holds a class `Search` whose `run()`
calls `initialize_islands`, `run_iteration` (→ `evolve_island` → `cycle`, then `migrate`) and
`finish` (→ `select_model`); the hall of fame is the class `HallOfFame` in `src/hall_of_fame.*`.
With `populations = 1` the search is the plain single-population algorithm of milestone 09.11.

Custom operators work **without changing the loop** because the loop never
mentions an operator: `SearchOptions` holds operator and loss *names*,
`Variation` builds nodes with those names, and evaluation resolves them in the
registry. `apps/custom_functions.cpp` registers `hypot` and a Huber loss and finds
`hypot(Fy, Fx)` for the resultant of two perpendicular forces.

### 6.2 Configuration (`SearchOptions`)

| Option | Default | Meaning |
|---|---|---|
| `unary_operators`, `binary_operators` | `{}`, `{+,-,*,/}` | registry names used by the search |
| `variables` | all features | allowed variables (explicit list prepared for 30.11) |
| `loss` | `mse` | registry name of the pointwise loss |
| `constraints` | size 20, depth 10 | section 5 |
| `population_size` | 64 | members, kept constant |
| `iterations` | 40 | each creates `population_size` offspring |
| `seed` | 0 | `std::mt19937_64` seed |
| `time_limit_seconds`, `target_loss` | none | optional stopping rules |
| `tournament_size` | 8 | distinct contestants |
| `tournament_win_probability` | 0.7 | k-th best wins with p(1-p)^k |
| `crossover_probability` | 0.2 | otherwise mutation (PySR default 0.2) |
| `mutation_weights` | 2,2,2,1,3,2 | see 6.4 |
| `max_attempts` | 10 | proposals per offspring before keeping the parent |
| `initial_max_size` | 7 | initial trees and new subtrees |
| `constant_scale` | 1 | new constants ~ N(0, scale²) |
| `optimize_probability` | 0.05 | constant optimization of an offspring |
| `optimization` | 60 evals | `ConstantOptimizationOptions` |
| `selection_tolerance` | 0.05 | see 6.7 |

`validate(options, functions, train)` checks everything **before** the search starts
and throws `invalid_argument` with a precise message:
- probabilities and sizes;
- operator names exist *with the right arity* (`"sin"` listed as binary is an error);
- no duplicate names;
- the loss exists;
- every argument limit refers to an operator in the search set, and a unary operator
  has no second limit;
- the exponent operator is in the binary set;
- variables are dataset columns.

Misconfiguration is far more common than bugs in the algorithm, so it pays to
reject it loudly.

### 6.3 Generating admissible trees (`Variation::grow`)

Random trees use a "grow" method with a **size budget** instead of a depth budget:

```cpp
const bool can_unary  = !unary_.empty()  && size_budget >= 2 && depth_budget >= 2;
const bool can_binary = !binary_.empty() && size_budget >= 3 && depth_budget >= 2;
if (!can_unary && !can_binary) return random_leaf(random);
// pick an operator uniformly among eligible ones; for a binary operator split the
// remaining budget: left gets U[1, budget-2], right gets what the left did not use
```

`grow_argument` is the place where constraints enter generation:
* the child budget is reduced to the operator's `ArgumentLimit`;
* for the exponent slot of `pow` with `constant_only`, a constant is drawn directly
  from the allowed range (an integer in [-⌊k⌋, ⌊k⌋] when `integer_only`).

Generated trees are therefore **admissible by construction**. The property test
checks 400 random trees against `violation()`. The caller chooses the size budget
uniformly, which controls the size distribution of the initial population.

### 6.4 Mutations and crossover

| Mutation | Effect | Applicable when |
|---|---|---|
| `perturb_constant` | c ← c + N(0, (0.5·max(1,\|c\|))²) | a constant exists |
| `change_operator` | rename a node to another operator of the same arity | ≥2 operators of that arity |
| `replace_leaf` | a leaf becomes a random variable or constant | always |
| `replace_subtree` | a node becomes a new grown subtree within the remaining size/depth | always |
| `insert_node` | wrap a node: `op(node)` or `op(node, leaf)` / `op(leaf, node)` | any operator exists |
| `delete_node` | an operator node is replaced by one of its children | an operator exists |

`crossover_once` swaps a random subtree of each parent and yields two children.
The weights favour structural growth (`insert_node`) and local edits over full
replacement, which is roughly the balance of PySR's defaults. Constants are mainly
tuned by the optimizer, not by `perturb_constant`.

**How the limits are guaranteed.** Raw edits (`mutate_once`, `crossover_once`)
may produce inadmissible trees, for example `insert_node` at max size. The public
`mutate`/`crossover` wrap them:

```cpp
for (std::size_t attempt = 0; attempt < max_attempts_; ++attempt) {
    Expression child = mutate_once(parent, mutations[distribution(random)], random);
    if (admissible(child)) { result.expression = std::move(child); return result; }
    ++result.inadmissible;
}
return result;  // empty: the search keeps a copy of the parent
```

`admissible()` = `violation()` of the constraints **plus** a symbol check (only
allowed operators with the right arity, only allowed variables). So no
inadmissible tree can enter the population, by construction and by filtering.
Both are tested. `SearchStatistics` counts rejected proposals
(`inadmissible_proposals`) and the cases where no admissible offspring was found
(`rejected_offspring`). The demo shows these numbers. Rejection with retry was
preferred over "repairing" a tree: it is simpler, unbiased, and the rejection rate
is a useful diagnostic.

### 6.5 Evaluation, selection and replacement

```cpp
const auto train_loss = [&](const Expression& expression) {
    ++statistics.loss_evaluations;
    try { return mean_loss(predict(expression, functions, train), train.targets, loss); }
    catch (const std::domain_error&) { ++statistics.failed_evaluations; return infinity; }
};
```

* **Tournament.** `tournament_size` distinct members are drawn by a partial
  Fisher–Yates shuffle and sorted by train loss. The k-th best wins with
  probability p(1−p)^k.
* **Replacement.** The child replaces the *oldest* member. Members are replaced
  in birth order, so a ring index (`oldest = (oldest + 1) % n`) implements this
  without storing ages. Aging (regularized evolution) keeps diversity: even a very
  good formula eventually leaves the population and survives only through its
  descendants and the hall of fame.

**Why p = 0.7.** With p = 0.9 the population converged prematurely on
`t·(v0 − c)`. On the projectile problem (3 seeds, 200 × 100 offspring) the setting
p = 0.9 recovered the law 0/3 times. p = 0.7 recovered it 3/3 times, with an older
version of the optimizer. This was the single most effective setting.

### 6.6 Constant optimization (coordinate search with a parabolic step)

The plan specifies coordinate search instead of PySR's BFGS: no gradients,
robust to the +∞ regions of undefined arithmetic, and easy to explain. For each
constant cᵢ in turn:

1. evaluate L(cᵢ + hᵢ) and L(cᵢ − hᵢ);
2. if the three losses are convex, evaluate the vertex of the parabola through
   them: c* = cᵢ − hᵢ (L₊ − L₋) / (2 (L₊ − 2L₀ + L₋));
3. accept the best of the (up to) four points. After a success hᵢ becomes the
   length of the accepted move; after a failure hᵢ is halved.

Stop when all steps are below `min_step · max(1, |cᵢ|)` or after `max_evaluations`.

The parabolic step matters a lot. A coefficient that enters the model linearly,
like a and b in a·x + b under MSE, has an exactly quadratic loss along its
coordinate. The vertex then lands on the optimum in one step. Pure compass search
(±h, halve on failure) stalled around 1e-9 MSE on the spring law within its
60-evaluation budget, because every refinement restarted from large steps. With the parabola, the test
`a·x + b` from (1, 0) reaches (2.5, 0.75) to 1e-9, and the search finds the spring
law with test MSE exactly 0.

The objective given by the search returns +∞ for inadmissible trees. This matters
because the optimizer can move a `pow` exponent: a move that violates
`ExponentLimit` is simply never accepted.

Where it runs:
* on a random 5 % of offspring;
* at the end of each iteration, on every hall-of-fame entry whose constants have
  not converged. An entry is refined again in later iterations while refinement
  still improves it.

### 6.7 Hall of fame, Pareto front and model selection

`hall` maps complexity → best candidate (by train loss). At the end it becomes a
**Pareto front**: entries in ascending complexity, keeping only those with strictly
lower loss than every simpler one. This matches PySR's `equations_` table.

Model selection uses the **validation** loss when validation data are given
(the plan requires it), otherwise the train loss:

```
threshold = max(min_loss · (1 + selection_tolerance), 1e-12 · loss of the simplest entry)
model     = the least complex front entry with loss <= threshold
```

Choosing the plain minimum was tried first and picked formulas of complexity
13–19 for the spring law. On noisy data a complex formula fits the noise slightly
better. On clean data, losses of 1e-30 versus 1e-20 differ only by round-off. The
relative 5 % tolerance handles the first case. The absolute floor (1e-12 of the
constant model's loss, i.e. "numerically zero") handles the second. PySR's default
`model_selection="best"` uses a related idea (losses within 1.5× of the minimum,
then the steepest log-loss drop per complexity). Ours is simpler and is enough for
now.

### 6.8 Stopping rules, statistics, determinism

`StopReason` is `iterations`, `time_limit` or `target_loss`. The time limit is
checked before every offspring, the target loss after every offspring and every
iteration. `SearchStatistics` reports completed iterations, offspring, loss
evaluations, failed (undefined) evaluations, inadmissible proposals, rejected
offspring and wall time.

Without a time limit, a run is **deterministic** for a fixed seed and standard
library. All randomness comes from one `mt19937_64`, and the iteration order is
fixed. (`std::*_distribution` implementations differ between standard libraries,
the same caveat as in `data/SPEC.md`.) `search_tests` runs the search twice and
compares the hall of fame exactly. Rerunning the 18-run grid of section 9 gave
identical results.

### 6.9 Observing a run (`SearchObserver`)

Two optional callbacks in `SearchOptions::observer` make a run visible without
touching the algorithm:

```cpp
struct SearchObserver {
    std::function<void(const OffspringEvent&)> on_offspring;     // every cycle
    std::function<void(const IterationSnapshot&)> on_iteration;  // init + each iteration
};
```

* `OffspringEvent` carries:
  - the cycle number and the operation (`insert_node`, `crossover`, `parent_copy`, …);
  - parent(s) and the child;
  - `proposal`: the child before constant optimization. Without optimization it is
    the same object as `child`;
  - the number of rejected proposals, whether constants were optimized, and the
    replaced slot;
  - `population`: the population before the replacement;
  - `tournament` (and `second_tournament` for crossover): a `TournamentDraw` with
    the drawn contestants as population indices, best first, and the position of
    the winner;
  - `hall_of_fame_updated`: whether the child became the best entry of its complexity.

  It is reported just before the child replaces the oldest member, so all references
  are valid.
* `IterationSnapshot` carries the population, the current Pareto front and the full
  hall of fame (one entry per complexity, including dominated ones), after
  initialization and after each iteration. The end-of-iteration constant refinement
  of the hall of fame happens before the snapshot. A final snapshot is added when a
  stopping rule ends an iteration early. Duplicate snapshots are suppressed.

The callbacks **consume no random numbers**, so an observed run is bit-identical
to an unobserved one; `observer_tests` checks this. It also checks the new fields:
- contestants are distinct and ranked, and the winner is the reported parent;
- a second tournament exists exactly for crossover;
- optimization keeps the shape and never worsens the loss;
- the hall-of-fame flag matches the update rule, mirrored from the snapshots.

The tournament records its draw into a reused `TournamentDraw`, and the
pre-optimization copy is made only when an observer is set. When no observer is
set, the cost is one empty `std::function` check per cycle. `Variation::Offspring`
has an `operation` field for the same purpose.

### 6.10 Expression template (`ExpressionTemplate`)

The plan asks for "a fixed template with one learned subtree and explicit lists of
allowed variables", the single-subexpression case of PySR's `TemplateExpressionSpec`.

```cpp
struct ExpressionTemplate {
    Expression outer;               // e.g. v0*t + f
    std::string placeholder = "f";  // variable name standing for the learned subtree
    Expression apply(const Expression& learned) const;           // outer with f replaced
    std::optional<Expression> match(const Expression& e) const;  // f, if e has the outer shape
};
SearchOptions::expression_template  // std::optional<ExpressionTemplate>
```

How it works:
* **Only the subtree evolves.** Inside `run_search` every candidate holds the learned
  subtree `f`. The `Variation` object, the constraints, the operator lists and
  `SearchOptions::variables` (the explicit allowed-variable list) all act on `f`.
  The outer part is never seen by the mutation code, so it cannot change. Its constants
  are fixed too.
* **Evaluation composes.** The training loss predicts with `shape->apply(f)`. Constant
  optimization therefore tunes only the constants of `f`.
* **Results are complete formulas.** Before validation and selection, the front and
  the final population are mapped through `apply`. So `predict(result.best.expression)`
  works as usual. Observers still see learned subtrees: this is documented and checked
  by the test.
* The placeholder may occur several times (`g * cos(g)`); `match` then requires the
  same subtree at every occurrence. Trees are compared structurally, constants by exact
  value.
* **Complexity limits apply to `f`.** The hall of fame is keyed by the size of `f`. The
  full size is `k·|f| + const`, so the order and the Pareto front are unchanged.
* `validate` rejects:
  - an empty placeholder or one that is a dataset feature;
  - a template without the placeholder;
  - outer variables that are not features;
  - outer operators that are not registered.

  The outer part may use any registered function, even one that is not in the
  search set. `sr_template` uses `cos` only in the outer part.

`sr_template` runs two templates on the generated physics data:
- `v0*t + f(t)` gives `f = -4.905·t·t`;
- `1.5*cos(f(t))` gives `f = 2t + 0.3`.

It then checks the invariants on every front entry and population member.

---

## 7. Programs

* **`sr_search [TRAIN [VALIDATION [TEST]]] [options]`**: the general tool. Without
  files it generates the clean spring problem in memory (used by CTest). It prints
  the statistics, the hall of fame and the selected model with train/validation/test
  loss. `--output DIR` writes `hall_of_fame.csv`
  (`complexity,train_loss,validation_loss,selected,expression`) and `result.json`
  (configuration, statistics, equation, losses; nonfinite numbers as `null`). The
  field names (`equation`, `complexity`, `test_loss`, `search_s`) mirror the PySR
  adapter, so the 30.11/07.12 comparison can read both. Options cover operators,
  loss, limits (`--max-size`, `--max-depth`, `--constraint OP:A[:B]`,
  `--max-exponent`, `--integer-exponent`), stopping rules and the main search
  parameters (`--tournament`, `--win-probability`, `--crossover`, `--optimize`);
  see `sr_search --help`. `--output` also writes `progress.csv`
  (`iterations,offspring,seconds,best_train_loss,front_size`, one row per snapshot).
  `--trace FILE` writes a JSON trace for the visualizer and the pipeline view, with
  this shape:
  - `label`, `features`, `target`;
  - `rows`: up to ~200 training rows;
  - `options`, including mutation weights, the optimization probability, `max_attempts`
    and `selection_tolerance`;
  - `data_sizes`: rows in train, validation and test;
  - `initial_population` and `initial_hall`: `[expression, loss]` pairs after initialization;
  - `snapshots`, one per iteration:
    - the population as `[complexity, loss]` and the Pareto front with expressions;
    - `counts`: operations and outcomes of that iteration's offspring;
    - `refined`: hall-of-fame entries improved by the end-of-iteration optimization;
  - `events`: the whole first iteration and every cycle that improved the best loss,
    capped at 400. Each event has:
    - parent, child and losses;
    - both tournaments (`t1`, `t2`) as ranked `[expression, loss]` lists with the winner;
    - `p`: the mutation probabilities among the kinds applicable to the parent;
    - `proposal`: the child before constant optimization;
    - `hall_before` and `hall_updated`;
    - `removed`: the replaced oldest member;
  - `result`.

  Plot-only numbers are written with 6 significant digits to keep traces small.
* **`sr_custom [PROJECTILE_CSV]`**: registers `cosh`, `hypot` and a Huber loss (until 13.12 the
  example registered `exp`, which is now built in),
  evaluates them, shows rejected cases (overflow, duplicate registration), and then
  runs the unchanged search with `hypot` and the Huber loss.
* **`sr_constraints [PROJECTILE_TRAIN_CSV]`**: prints the violation message for six
  hand-written trees (exponent too large, not an integer, not a constant, argument
  too large…). It then runs a constrained search on the projectile data and checks
  that every member and hall-of-fame entry is admissible; otherwise it exits with an
  error.

* **`sr_template`**: the template demo described in 6.10. It exits with an error if
  any returned candidate breaks the outer structure or uses a forbidden variable in `f`.
* **`sr_benchmark`** (`apps/benchmark/main.cpp` over the `sr_benchmark_tools` library): the measurement tool for 30.11/07.12.
  - `plan DATA PLAN.csv [--budget 90] [--seeds 0,1,2]` writes the frozen run list. Each
    row holds the problem, variant, seed, budget, `max_size` 20, `max_depth` 8, the
    operators and the **target loss**. The target is `1e-10·Var(y_train)` for clean
    data and `1.5·σ²` for noisy data; σ is recomputed from the clean training targets
    exactly as the generator does. PySR reads the same file, so both systems get the
    same numbers.
  - `search PLAN DATA OUT [--only RUN]` runs the C++ search for the whole budget. Two
    observers record when the best train loss first reached the target ("time to
    target"); observers do not change the run. Each run directory gets `summary.csv`,
    `predictions.csv` (test target, prediction) and `hall_of_fame.csv`. A failing run
    still writes `summary.csv`, with `status=failed` and the message.
  - `eval DATA OUT.csv` times `predict` on the three true formulas (ns per row).
  - `compare PLAN DATA RESULTS [TEX_DIR]` scores both systems with the same code. From
    each system's test predictions it computes:
    - the test MSE;
    - the NMSE against the noiseless targets: the clean test file has the same inputs
      as the noisy one;
    - "recovered" (NMSE ≤ 1e-5);
    - medians per problem and variant.

    It writes `runs.csv`, `summary.md` and the LaTeX tables in `report/generated/`.
    Missing and failed runs appear as such.
* **`baseline/run_pysr.py --plan PLAN`**: the PySR side of the benchmark. It imports
  Julia once and warms up once per operator set; both times are recorded and
  excluded from the search time. For every plan row it then runs a fresh
  `PySRRegressor`, with the plan's settings and PySR defaults otherwise.
  - `early_stop_condition` is a Julia closure that stores `time()` the first time a
    hall-of-fame loss reaches the target, and always returns `false`. This gives the
    same "time to target" as the C++ observer without stopping the run.
  - The formula is selected with the C++ rule (simplest front entry with validation
    MSE ≤ 1.05·minimum).
  - It writes the same `summary.csv` columns and `predictions.csv`. `--microbenchmark`
    times `eval_tree_array` of SymbolicRegression.jl inside Julia.
* **`scripts/run_benchmark.sh`** runs everything in order:
  1. builds Release and generates the data into `results/benchmark/data`;
  2. writes the plan and `environment.txt` (commit, CPU, compiler, data SHA-256);
  3. pins every run to one CPU with `taskset`;
  4. runs C++ and then PySR;
  5. deletes PySR's pickled checkpoints and runs `compare`.
* **`scripts/check_clean_build.sh`** extracts `git archive HEAD` into a temporary
  directory, then configures, builds and runs `ctest` there.

Example (`sr_constraints`):

```
pow(t, 2.5) -> exponent 2.5 of pow must be an integer
pow(t, 4) -> exponent 4 of pow exceeds |3|
cos(*(2, +(t, 1))) -> argument 1 of cos has size 5 > 3
...
Inadmissible proposals rejected: 1144
Admissible members and hall-of-fame entries: 69 of 69
```

---

## 8. Tests

`ctest` runs 13 targets:
- three test executables;
- seven programs, including `sr_template` and `sr_microbenchmark`;
- the benchmark pipeline end to end (`plan` → `search` → `compare`) with a 0.05 s
  budget. CTest fixtures order these steps after `generate_data`. The suite passes in
Debug, in Release and with AddressSanitizer + UndefinedBehaviorSanitizer
(`-DSR_SANITIZERS=ON`). It compiles without warnings under
`-Wall -Wextra -Wpedantic -Wconversion -Wshadow`.

`tests/test_search.cpp` groups:

| Group | Verifies |
|---|---|
| `tree_editing_tests` | preorder indices, `replaced` at root/inner/last node, originals unchanged, out-of-range errors, constants round trip |
| `pow_tests` | integer/fractional/negative powers; undefined `(-8)^(1/3)`, `0^-1`; overflow `10^400`, `(-1e300)^2` |
| `constraint_tests` | each limit exactly at the boundary passes and one step beyond fails (size, depth, each argument of unary/binary operators, exponent value/integer/constant, nested power); invalid settings rejected |
| `option_validation_tests` | 27 invalid configurations rejected by `validate` and by `fit`, including unregistered or wrong-arity operators and limits for operators outside the set |
| `predict_matches_evaluate_tests` | compiled prediction equals the reference interpreter on 300 random trees, including failures |
| `variation_property_tests` | 10 seeds × (40 generated trees + 400 steps): every generated tree and every returned offspring is well-formed and admissible; some raw edits *are* inadmissible (the limits are actually exercised); each mutation does what its name says |
| `constant_optimization_tests` | `a·x+b` fitted to (2.5, 0.75); evaluation budget; tree without constants; forbidden (+∞) region never entered |
| `search_tests` | determinism; Pareto shape; iteration/target/time stopping rules; spring law recovered with 5 nodes and test MSE < 1e-20 on new data; CSV output |
| `observer_tests` | one event per offspring in order, known operation names, crossover ⇔ second parent (and second tournament), the oldest slot is replaced, tournament contestants are distinct and ranked with the winner as parent, optimization keeps the shape and never worsens the loss, the hall-of-fame flag matches the update rule, snapshot halls ascend and contain the front, snapshots after init and each iteration, and an observed run equals an unobserved one |
| `constrained_search_tests` | the final population and hall of fame of a constrained search are admissible; rejections happened |
| `undefined_arithmetic_search_tests` | data contain x = 0 and the operators include `/` and `pow`: undefined candidates occur and are rejected, and x² is still found |
| `template_tests` | `apply`/`match`, including a repeated placeholder; a templated search on projectile data:<br>- the observer sees only subtrees without `v0` and within `max_size`;<br>- every front entry and population member matches the outer structure;<br>- the learned subtree uses only `t` and is admissible;<br>- `-4.905·t²` is found with a train MSE below 1e-20;<br>- the run is reproducible.<br>Five invalid templates are rejected. |
| `custom_operator_search_tests` | a custom `hypot`, a custom loss (call counter) and a throwing custom unary operator: the loss drives the search, `hypot` is found, domain errors are rejected |

---

## 9. Results of the C++/PySR comparison: four iterations (07.12–14.12)

| | v1 | v2 | v3 | v4 |
|---|---|---|---|---|
| main suite (3 laws, 18 tasks): C++ / PySR recovered | 18 / 18 | 18 / 18 | 18 / 18 | 18 / 18 |
| extended suite (9 laws, 135 tasks): C++ recovered | 101 | 113 | 126 | **130** |
| extended suite: PySR recovered | 122 | 121 | 123 | 125 |
| head to head C++ : PySR (sign test p) | 37 : 92 (1.4e-6) | 67 : 58 (0.47) | 92 : 36 (7.9e-7) | **119 : 14 (6.4e-22)** |
| extended: median time to target C++ / PySR [s] | 4.29 / 2.14 | 2.56 / 1.71 | 1.83 / 1.91 | **0.63** / 1.82 |

* **v1** (single population of 64, coordinate search). The main suite is a tie. On the extended
  suite PySR is clearly better. The diagnosis found four causes:
  - bloated approximations: lens 19 nodes vs 7;
  - coupled constants, which coordinate search cannot fit (damped oscillation);
  - 3x slower evaluation (11.9–34.1 vs 3.9–13.0 ns per row);
  - a single population that stalls.
* **v2** (column-wise `Evaluator`, simplification, adaptive parsimony, BFGS with 200
  evaluations for 15% of offspring). The result is a tie. Lens went 8 → 15 and relativistic mass
  5 → 11. Resonance fell 12 → 5, which turned out to be seed variance of one population (dev:
  11/15).
* **v3** (4 islands × 32 with Pareto-front migration; dev data: 145/162 vs 116/162 for one
  population). C++ is significantly better at every noise level: 33:10, 30:14, 29:12. C++
  reaches the target sooner on 7 of 9 laws. PySR still recovers damped oscillation (14 vs 12)
  and resonance (13 vs 12) more often.
* **v4** (profile-guided speedups, same algorithm; section 4.3). `perf` showed three bottlenecks
  inside constant optimization: a non-vectorized separate inf/NaN pass (19% of CPU time), a tree
  copy per trial (17%) and scalar libm `cos`/`exp`/`sin` (11%). After the fixes one loss
  evaluation takes 2.03 µs instead of 6.10 µs, and the search makes 2.6–4.0x more evaluations per
  second (1.5–2.8x without libmvec, with bit-identical results). With the same budget C++ now
  reaches the target sooner on all 9 laws and recovers each law at least as often as PySR:
  41:4, 40:4, 38:6 per noise level; 18:0 in the main suite. Profiles and throughput:
  `results/profile/`, `scripts/profile/`.
* All settings were chosen on separate dev data (seed 777) and dev search seeds (100–105), never
  on the test tasks.
* Timing caveat: the laptop throttles to about 1.9 GHz under long all-core load, so times are
  compared only within one series.
  - In the extended suite C++ and PySR run at the same time on separate cores, so their times are
    comparable.
  - In the main suite they run one after the other, so its times are indicative only.
* Raw results live in `results/v1`, `results/v2`, `results/v3` and (v4) `results/benchmark` and
  `results/extended`. Only aggregates are in git.
  - In the v4 series PySR's main-suite times were also much shorter than in the v3 series (median
    0.46 vs 1.08 s), which confirms that only relative times within a series are comparable.

## 10. Presentation and visualizer (`presentation/`)

The 23.11 presentation is built from the same real runs that the tests and docs
describe. Nothing in it is mocked.

| File | Role |
|---|---|
| `make_traces.sh` | builds Release, generates data, runs `sr_search` five times with `--trace` and `--output`, writes `traces.js` and `data/*.csv` |
| `traces.js` | `window.SR_TRACES = [...]`: five traces, each with `id` and the true law (spring, projectile, constrained projectile with `pow`, oscillator, and a deliberately included failed run) |
| `visualizer.html` | self-contained viewer (no CDN, works from `file://` and offline) |
| `pipeline.html` | step-by-step map of the whole pipeline (data → random start → evolution loop → selection), filled with the recorded run |
| `common.js` | helpers shared by both pages: formula parser and printer, `markDiff`, tree drawing |
| `slides.tex` | Beamer deck, 17 slides; pgfplots charts read `data/*.csv` |
| `README.md` | preparation commands, timed speaker script, live-demo runbook, expected questions (Polish) |
| `jak_czytac_wizualizacje.md` | plain-language Polish guide to the viewer and the algorithm, walked through with real cycles and numbers from the projectile run |

`traces.js` is a script rather than JSON because browsers block `fetch()` of local
files. A `<script src>` works from `file://`.

**The viewer** explains itself to someone who has never seen the algorithm:
* **Header.** An intro box summarizes the cycle in one line ("pick parent → change →
  check limits → compute error → insert ↺"). A run box shows:
  - the data;
  - the **true law** (added to each trace by `make_traces.sh`, never seen by the search);
  - the operators and population settings;
  - the found formula.
* **Section 1, one cycle step by step.** The **Step** button (→) walks through the six
  stages of a recorded cycle (tournament, change, limits, evaluation, constants,
  replacement). An explanation panel describes each stage with the numbers of that
  cycle:
  - the tournament size and win probability;
  - what the specific mutation did;
  - how many proposals the limits rejected, and the node count and depth against the limits;
  - whether the child is better or worse than its parent and why a worse child is kept;
  - whether constants were optimized;
  - which population slot was replaced and why (ring of the oldest members).

  The child appears from stage 2 on. A population strip shows the replaced slot and
  the next oldest slots. Shift+→ moves to the next cycle and **Auto** plays the
  cycles.
* **What changed.** `markDiff(parent, child, operation)` walks both trees top-down
  until the first difference. Every mutation and crossover edits one place, so this
  is the whole change. The operation name selects the interpretation:
  - `insert_node`: the new node and its new leaf are marked; the wrapped original is
    outlined dashed;
  - `delete_node`: the removed node and its dropped children are marked;
  - `change_operator`: only the renamed node;
  - other mutations and crossover: the replaced subtree in parent and child, with a
    shaded box; for crossover, the donated subtree is found in the second parent by
    structural equality and marked too.
* **Tree drawing.** The layout is width-aware: each leaf slot is as wide as its label
  and parents are centred over their children. Edges run from the bottom edge of a
  parent to the top edge of a child, and node fills are opaque, so no line crosses a
  label. Wide trees scroll horizontally instead of shrinking.
* **Section 2, the whole run.** A slider or play button over snapshots drives three
  linked charts, each with a "how to read" note:
  - the best train loss versus offspring (log scale);
  - the Pareto front over the population cloud;
  - the fit of the lowest-loss formula: data and curve for one feature, or predicted
    versus observed for two.

  A live table lists the current Pareto front with formulas.
* **Section 3, the result.** The true law next to the selected formula, the test
  error, statistics and the final front table. A glossary at the bottom defines
  population, tournament, mutation, crossover, limits, MSE, complexity, Pareto front
  and iteration.

Implementation notes:
* It parses `Expression::to_string()` output with a small recursive-descent parser.
* It evaluates formulas in JS for the fit chart, using built-in operators plus `hypot`
  and `exp`.
* It prints infix formulas with Polish decimal commas.
* Charts are hand-written SVG and follow the data-viz rules:
  - one axis per chart;
  - a validated blue/orange palette in light and dark;
  - neutral grey for the de-emphasized population;
  - hover tooltips;
  - text never in series colours.
* Exact zero losses are drawn at a 1e-32 floor.
* Keyboard: → step, Shift+→ next cycle, ← previous cycle, space plays the run.
* Deep links set the state, e.g. `visualizer.html#run=1&event=15&stage=1&snap=40`
  (indices from 0), so a presenter can jump to a prepared example. Headless Chrome
  screenshots use the same mechanism.

**The pipeline view** (`pipeline.html`) answers "how do we get from measurements to
a formula?" in one picture. Its style is a left-to-right infographic: rounded
groups, cards with line icons, rounded connectors with dots, orange for data and
evolution, blue for the final stage. It is drawn on a fixed 1600×900 stage scaled
to the window, so it behaves like a slide.

The groups:
* **Measurements:** train, validation and test, plus the hidden true law. The law
  is blurred until the last step.
* **Start:** settings, the random initial population and the initial hall of fame.
  The population is shown as a colour grid (darker = lower loss) with the size
  histogram.
* **Evolution loop:** seven cards for one cycle (tournament, mutation or crossover,
  limits, evaluation, constant tuning, hall of fame, replacement of the oldest),
  plus an "end of iteration" strip. Arrows show "next cycle" and "next iteration",
  and a retry arrow appears when the limits rejected a proposal.
* **Result:** Pareto front with validation losses, the selection threshold, the
  test loss and the final formula next to the true law.

Every step lights one card and the arrow that leads into it. A narration bar
explains the step with that cycle's numbers. The dashed validation and test wires
run along the bottom to the final stage, because those sets are used only there.

What the cards show with real data:
* **Tournament:** the eight ranked contestants with their losses, the chance of each
  rank, p(1−p)^k, and the winner.
* **Mutation or crossover:** the 80/20 split, the six mutation tiles with their
  probabilities among the kinds applicable to that parent (inapplicable ones struck
  through), the chosen one outlined, and parent → child trees with the change
  marked.
* **Limits:** size and depth against the limits, and rejected then accepted proposals.
* **Evaluation:** the MSE versus the parent and a measured-versus-predicted scatter.
* **Constant tuning:** the 5% draw, and the formula before and after when it happens.
* **Hall of fame:** the previous record of that size and whether it was replaced.
* **Replacement:** the population ring with the replaced slot and the member that
  leaves.

Steps:
* **Order.** 4 preparation steps, then 7 steps for every recorded cycle, one
  end-of-iteration step per iteration, and 4 final steps (517 steps for the spring
  run).
* **Cycles without a new record.** After the first iteration only cycles that
  improved the best loss are recorded. The end-of-iteration step summarizes the
  others: counts and constant refinements.
* **Jumps:** next cycle (C), next record (R), end of iteration (I), result (E),
  autoplay (space) and a step slider.
* **Deep links:** `pipeline.html#run=spring&step=172`.

All 4288 steps of the five traces render without errors.

The slides cite only measured numbers. Their plots and the visualizer are
generated from the same runs, and `make_traces.sh` reproduces them
deterministically; only the timing fields change between runs.

---

## 11. Decision log

| Decision | Alternatives | Reason |
|---|---|---|
| Trees by value, immutable edits | shared pointers, in-place edits | no aliasing between parents and offspring; trees are small |
| Operators by name + registry | virtual node classes, templates | custom operators need no change in tree or search code |
| `domain_error` → +∞ loss | protected operators (e.g. x/0 = 0) | honest formulas; same convention as PySR |
| Preorder index addressing | parent pointers, paths | one integer identifies a node; easy uniform sampling |
| Compiled postfix in `predict` | interpret the tree per row | removes name lookups from the hot loop; reference interpreter kept for tests |
| Constraints as `violation()` messages | bool checks | self-explaining tests and demos |
| Admissible-by-construction generation + filter with retry | repair invalid trees | simple and unbiased; rejection rate is a diagnostic |
| Regularized evolution (replace oldest) | replace worst, generational GA | proven in PySR; keeps diversity |
| Tournament p = 0.7 | PySR's 0.982 with 31 populations | one population needs less selection pressure (6.5); kept for the islands |
| Islands: 4 x 32 with Pareto-front migration (v3) | one population of 64 (v1, v2); PySR's 31 x 27 | a single population often stalls in a bloated approximation; on dev data 4 x 32 recovered 145/162 vs 116/162, 8 x 32 was equal |
| `Search` class with one method per step, `HallOfFame` class | one 300-line function with lambdas | the algorithm reads top-down from `run()`; each step can be read and debugged alone |
| Coordinate search with parabolic step | BFGS (PySR), Nelder–Mead | required by the plan; derivative-free; exact for linear coefficients |
| Validation selection with tolerance and round-off floor | plain minimum, PySR "best" score | plain minimum overfits; simple rule is enough so far |
| No simulated annealing, no adaptive parsimony, no simplification | as in PySR | outside the agreed scope for now; candidates for later work |
| Observer callbacks instead of logging inside the search | printing from `fit`, a trace file written by the library | the library stays I/O-free; any front end (CLI trace, tests, future GUI) can observe; no effect on results |
| Offline hand-written SVG viewer fed by `traces.js` | chart library from a CDN, a live server | must work in a lecture room without network or a build step |
| Pipeline view on a fixed 1600×900 stage with cards placed by coordinates | responsive flow layout, a graph-layout library | the map must look the same on every projector and wires need exact anchor points; scaling the stage keeps it slide-like |
| Tournament draws and the pre-optimization child exposed through the observer | recomputing them in the front end | the front end cannot replay the random numbers; exposing them costs nothing when no observer is set |
| Template: candidates hold only the learned subtree; results are composed | evolve full trees and protect the outer nodes | the variation code needs no change and cannot touch the outer part by construction |
| Benchmark: whole 90 s budget + "time to target" | early stop at the target | early stopping froze the first (often bloated) formula that reached the target; running the full budget lets both systems simplify, while time to target still measures speed |
| Metrics computed by one C++ tool from exported predictions | each system scores itself | identical code and data for both; Python only drives PySR, as the plan requires |
| PySR at its defaults except for the shared settings | force PySR to one population like the C++ search | compares against PySR as it is normally used; the shared settings are exactly those listed in the plan (operators, loss, limits, precision, one thread, budget) |
| Same selection rule for both systems | PySR's own `model_selection` | otherwise selection would differ, not the search |
| Library modules per responsibility, thin `main` functions, shared `cli` and `text` helpers (13.12) | one large source per program | the entry point and the data flow are visible; benchmark logic is testable and reused; no duplicated parsing code |
| `enum class Operator`/`Loss` for built-ins, names kept in trees | operators only as strings; an enum in the tree nodes | one definition of the built-in names; custom functions stay possible because trees still store names |

---

## 12. Known limitations and next steps

* No simulated annealing and only simple algebraic simplification (constant folding and four
  identities); islands (v3) replaced the single population of v1/v2
  (see section 9 for their visible effects).
* `selection_tolerance` and the round-off floor are heuristics. The
  final comparison should report the full Pareto front as well as the selected
  model.
* Nested constraints (PySR `nested_constraints`, e.g. no `cos` inside `cos`) are
  not implemented. They were not part of the plan.
* The template supports one learned subtree (as planned). PySR's specs with several
  subexpressions and parameters are not implemented.
* The comparison uses three synthetic laws and three seeds; it shows tendencies, not
  statistically significant differences (see section 9). Harder laws or a shorter
  budget would be needed to separate the systems by quality.
* Evaluation is row by row through `std::function`; a column-wise evaluator is the
  main performance reserve according to the microbenchmark.
* `sr_search` has no `--template` option because there is no text parser for formulas.
  Templates are built in C++, as in `apps/template.cpp`.
