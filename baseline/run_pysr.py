"""Runs PySR for the C++/PySR comparison. Python only drives PySR: the run list (plan.csv)
comes from `sr_benchmark plan` and all metrics are computed by `sr_benchmark compare`.

Pilot (environment check):   run_pysr.py --problem spring --variant clean
Benchmark (frozen run list): run_pysr.py --plan results/benchmark/plan.csv --output results/benchmark/pysr
"""

import argparse
import csv
import hashlib
import importlib.metadata
import json
import math
import os
from pathlib import Path
import platform
import sys
import time

ROOT = Path(__file__).resolve().parents[1]


def arguments():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--data", type=Path, default=Path("artifacts/data"))
    parser.add_argument("--output", type=Path, default=None)
    parser.add_argument("--problem", choices=["spring", "projectile", "oscillator"], default="spring")
    parser.add_argument("--variant", choices=["clean", "noisy"], default="clean")
    parser.add_argument("--seed", type=int, default=0)
    parser.add_argument("--iterations", type=int, default=20)
    parser.add_argument("--timeout", type=float, default=30)
    parser.add_argument("--plan", type=Path, help="benchmark mode: run every row of this plan")
    parser.add_argument("--only", help="benchmark mode: run only this run name, e.g. spring_clean_s0")
    parser.add_argument("--shard", default="0/1",
                        help="benchmark mode: K/N runs the plan rows with index %% N == K (parallel pinned processes)")
    parser.add_argument("--microbenchmark", type=Path, help="benchmark mode: write evaluation timings to this CSV")
    parser.add_argument("--micro-seconds", type=float, default=2)
    args = parser.parse_args()
    if args.iterations < 1 or not math.isfinite(args.timeout) or args.timeout <= 0 or args.seed < 0:
        parser.error("iterations and timeout must be positive; seed must be nonnegative")
    if args.output is None:
        args.output = Path("artifacts/pysr-pilot") if args.plan is None else Path("results/benchmark/pysr")
    return args


def configure_environment():
    # Keep first-import downloads/caches local; configure before importing Julia/numpy.
    os.environ["JULIA_DEPOT_PATH"] = str(ROOT / ".tools/julia-depot")
    os.environ["PYTHON_JULIAPKG_PROJECT"] = str(ROOT / ".tools/julia-project")
    for variable in ["JULIA_NUM_THREADS", "OPENBLAS_NUM_THREADS", "OMP_NUM_THREADS", "MKL_NUM_THREADS"]:
        os.environ[variable] = "1"


def load(np, data, problem, variant, split):
    path = data / f"{problem}_{variant}_{split}.csv"
    with path.open(newline="") as stream:
        reader = csv.DictReader(stream)
        names = reader.fieldnames
        if not names or len(names) < 2 or names[-1] != "y" or len(set(names)) != len(names):
            raise ValueError(f"Invalid generated dataset header: {path}")
        rows = list(reader)
        if not rows or any(set(row) != set(names) or None in row.values() for row in rows):
            raise ValueError(f"Empty or malformed dataset: {path}")
        x = np.array([[float(row[name]) for name in names[:-1]] for row in rows], dtype=np.float64)
        y = np.array([float(row["y"]) for row in rows], dtype=np.float64)
    if not np.isfinite(x).all() or not np.isfinite(y).all():
        raise ValueError(f"Nonfinite dataset values: {path}")
    return x, y, names[:-1], hashlib.sha256(path.read_bytes()).hexdigest()


def load_splits(np, data, problem, variant):
    splits = {split: load(np, data, problem, variant, split) for split in ["train", "validation", "test"]}
    if len({tuple(split[2]) for split in splits.values()}) != 1:
        raise ValueError("Feature names/order differ across splits")
    return splits


def versions(np, jl):
    return dict(python=platform.python_version(), pysr=importlib.metadata.version("pysr"), numpy=np.__version__,
                julia=str(jl.seval("string(VERSION)")),
                symbolic_regression=str(jl.seval("string(Base.pkgversion(SymbolicRegression))")))


def validation_losses(np, model, x, y):
    """(validation MSE, complexity, index) for every equation with finite validation predictions."""
    candidates = []
    for index, row in model.equations_.iterrows():
        with np.errstate(all="ignore"):
            prediction = np.asarray(model.predict(x, index=int(index)), dtype=np.float64)
            error = float(np.mean((prediction - y) ** 2)) if np.isfinite(prediction).all() else math.inf
        candidates.append((error, int(row["complexity"]), int(index)))
    return candidates


def select(candidates, tolerance=0.05):
    """The selection rule of the C++ search (SearchOptions::selection_tolerance): the least complex
    entry whose validation loss is <= max(min * (1 + tolerance), 1e-12 * loss of the simplest)."""
    finite = sorted((c for c in candidates if math.isfinite(c[0])), key=lambda c: c[1])
    if not finite:
        raise RuntimeError("No candidate has finite validation predictions")
    minimum = min(c[0] for c in finite)
    simplest = min(candidates, key=lambda c: c[1])[0]
    threshold = max(minimum * (1 + tolerance), 1e-12 * simplest if math.isfinite(simplest) else 0.0)
    return next(c for c in finite if c[0] <= threshold)


# ---------------------------------------------------------------- pilot

def pilot(args):
    args.output.mkdir(parents=True, exist_ok=True)
    print("Importing PySR/Julia (first run may download and compile dependencies)...", flush=True)
    started = time.perf_counter()
    from pysr import PySRRegressor, jl
    import numpy as np

    startup_s = time.perf_counter() - started
    splits = load_splits(np, args.data, args.problem, args.variant)
    (train_x, train_y, names, _), (val_x, val_y, _, _), (test_x, test_y, _, _) = splits.values()
    options = dict(
        binary_operators=["+", "-", "*", "/"],
        unary_operators=["cos"] if args.problem == "oscillator" else [],
        populations=1, population_size=32, ncycles_per_iteration=50, maxsize=20, maxdepth=8, precision=64,
        parallelism="serial", deterministic=True, random_state=args.seed, batching=False, warm_start=False,
        progress=False, verbosity=0, output_directory=str(args.output / "equations"),
    )
    print("Warming up Float64 search on a separate disposable model...", flush=True)
    started = time.perf_counter()
    PySRRegressor(**options, niterations=1, run_id="warmup").fit(train_x[:16], train_y[:16], variable_names=names)
    warmup_fit_s = time.perf_counter() - started

    print("Running fresh pilot search...", flush=True)
    model = PySRRegressor(**options, niterations=args.iterations, timeout_in_seconds=args.timeout, run_id="pilot")
    started = time.perf_counter()
    model.fit(train_x, train_y, variable_names=names)
    search_fit_s = time.perf_counter() - started

    validation_mse, complexity, index = min(c for c in validation_losses(np, model, val_x, val_y) if math.isfinite(c[0]))
    test_prediction = np.asarray(model.predict(test_x, index=index), dtype=np.float64)
    with np.errstate(over="ignore", invalid="ignore"):
        test_mse = float(np.mean((test_prediction - test_y) ** 2))
    if not np.isfinite(test_prediction).all() or not math.isfinite(test_mse):
        raise RuntimeError("Validation-selected formula is invalid on test data")
    selected = model.equations_.loc[index]
    model.equations_[["equation", "loss", "complexity"]].to_csv(args.output / "equations.csv", index=False)
    with (args.output / "predictions.csv").open("w", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(["target", "prediction"])
        writer.writerows(zip(test_y.tolist(), test_prediction.tolist()))
    result = dict(
        mode="environment_pilot", problem=args.problem, variant=args.variant, seed=args.seed,
        equation=str(selected["equation"]), complexity=complexity, train_mse=float(selected["loss"]),
        validation_mse=validation_mse, test_mse=test_mse, startup_s=startup_s, warmup_fit_s=warmup_fit_s,
        search_fit_s=search_fit_s,
        timing_note="search_fit_s excludes import/warmup, but includes Python fit and export overhead; not pure kernel time",
        data_sha256={name: split[3] for name, split in splits.items()},
        versions=versions(np, jl),
        settings=options | dict(niterations=args.iterations, timeout_in_seconds=args.timeout),
    )
    (args.output / "result.json").write_text(json.dumps(result, indent=2, allow_nan=False) + "\n")
    copy_julia_project(args.output)
    print(json.dumps({key: result[key] for key in ["equation", "complexity", "test_mse", "search_fit_s"]}, indent=2))
    print(f"Saved result.json, equations.csv and predictions.csv in {args.output}")


def copy_julia_project(output):
    # Preserve the actual Julia resolution as well as Python's committed lockfile.
    for filename in ["Project.toml", "Manifest.toml"]:
        source = ROOT / ".tools/julia-project" / filename
        (output / filename).write_bytes(source.read_bytes())


# ---------------------------------------------------------------- benchmark

def read_plan(path):
    with path.open(newline="") as stream:
        rows = list(csv.DictReader(stream))
    if not rows:
        raise ValueError(f"Empty plan: {path}")
    for row in rows:
        row["seed"] = int(row["seed"])
        row["budget_s"] = float(row["budget_s"])
        row["max_size"] = int(row["max_size"])
        row["max_depth"] = int(row["max_depth"])
        row["binary"] = row["binary"].split()
        row["unary"] = row["unary"].split()
        row["target_loss"] = float(row["target_loss"])
        row["run"] = f"{row['problem']}_{row['variant']}_s{row['seed']}"
    return rows


def search_options(row):
    """Settings shared with the C++ runs; everything else stays at PySR's defaults."""
    return dict(binary_operators=row["binary"], unary_operators=row["unary"], maxsize=row["max_size"],
                maxdepth=row["max_depth"], elementwise_loss="L2DistLoss()", precision=64, parallelism="serial",
                deterministic=True, random_state=row["seed"], batching=False, warm_start=False, progress=False,
                verbosity=0)


def write_summary(directory, row, status, equation, complexity=None, train=None, validation=None, seconds=None,
                  time_to_target=None, stop_reason=""):
    """Same columns as the summary.csv written by `sr_benchmark search`."""
    def number(value):
        return "" if value is None or not math.isfinite(value) else repr(float(value))

    with (directory / "summary.csv").open("w", newline="") as stream:
        writer = csv.writer(stream, quoting=csv.QUOTE_MINIMAL, lineterminator="\n")
        writer.writerow(["system", "problem", "variant", "seed", "status", "complexity", "train_mse",
                         "validation_mse", "search_s", "time_to_target_s", "stop_reason", "evaluations", "equation"])
        writer.writerow(["pysr", row["problem"], row["variant"], row["seed"], status,
                         "" if complexity is None else complexity, number(train), number(validation),
                         number(seconds), number(time_to_target), stop_reason, "",
                         equation.replace("\n", " ")])


def benchmark(args):
    shard, shards = (int(part) for part in args.shard.split("/"))
    if shards < 1 or not 0 <= shard < shards:
        raise ValueError("--shard expects K/N with 0 <= K < N")
    plan = [row for index, row in enumerate(read_plan(args.plan))
            if args.only in (None, row["run"]) and index % shards == shard]
    if not plan:
        raise ValueError("No plan row matches --only")
    args.output.mkdir(parents=True, exist_ok=True)
    print("Importing PySR/Julia...", flush=True)
    started = time.perf_counter()
    from pysr import PySRRegressor, jl
    import numpy as np

    startup_s = time.perf_counter() - started
    # First time the best train loss reached the target, stored by the early-stop hook below.
    jl.seval("const sr_first_hit = Ref(NaN)")

    # JIT compilation is separated from the timed runs: one disposable search per operator set,
    # with the same kind of early-stop hook as the measured runs.
    warmup = {}
    for operators in sorted({(tuple(r["binary"]), tuple(r["unary"])) for r in plan}):
        row = next(r for r in plan if (tuple(r["binary"]), tuple(r["unary"])) == operators)
        x, y, names, _ = load(np, args.data, row["problem"], row["variant"], "train")
        started = time.perf_counter()
        model = PySRRegressor(**search_options(row), niterations=2, run_id=f"warmup{shard}",
                              output_directory=str(args.output / "_warmup"),
                              early_stop_condition="(loss, complexity) -> (loss <= 0.0 && isnan(Main.sr_first_hit[]) "
                                                   "&& (Main.sr_first_hit[] = time()); false)")
        model.fit(x[:32], y[:32], variable_names=names)
        warmup[" ".join(operators[0] + operators[1])] = time.perf_counter() - started
    print(f"Startup {startup_s:.1f} s, warm-up {sum(warmup.values()):.1f} s", flush=True)

    if args.microbenchmark:
        microbenchmark(args, np, jl)

    for row in plan:
        directory = args.output / row["run"]
        directory.mkdir(parents=True, exist_ok=True)
        (directory / "predictions.csv").unlink(missing_ok=True)
        print(f"{row['run']}: ", end="", flush=True)
        try:
            splits = load_splits(np, args.data, row["problem"], row["variant"])
            (train_x, train_y, names, _), (val_x, val_y, _, _), (test_x, test_y, _, _) = splits.values()
            condition = (f"(loss, complexity) -> (loss <= {row['target_loss']!r} && isnan(Main.sr_first_hit[]) "
                         f"&& (Main.sr_first_hit[] = time()); false)")
            settings = search_options(row) | dict(niterations=1_000_000, timeout_in_seconds=row["budget_s"],
                                                  early_stop_condition=condition)
            model = PySRRegressor(**settings, run_id=row["run"], output_directory=str(directory / "equations"))
            jl.seval("Main.sr_first_hit[] = NaN")
            fit_started = time.time()
            started = time.perf_counter()
            model.fit(train_x, train_y, variable_names=names)
            search_s = time.perf_counter() - started
            first_hit = float(jl.seval("Main.sr_first_hit[]"))
            time_to_target = first_hit - fit_started if math.isfinite(first_hit) else None

            candidates = validation_losses(np, model, val_x, val_y)
            validation_mse, complexity, index = select(candidates)
            selected = model.equations_.loc[index]
            model.equations_[["complexity", "loss", "equation"]].assign(
                validation_mse=[c[0] for c in candidates]).to_csv(directory / "equations.csv", index=False)
            with np.errstate(all="ignore"):
                prediction = np.asarray(model.predict(test_x, index=index), dtype=np.float64)
            result = dict(run=row["run"], plan=row, equation=str(selected["equation"]), complexity=complexity,
                          train_mse=float(selected["loss"]), validation_mse=validation_mse, search_fit_s=search_s,
                          time_to_target_s=time_to_target, startup_s=startup_s, warmup_fit_s=warmup,
                          timing_note="search_fit_s and time_to_target_s are measured from the start of fit "
                                      "(Python overhead included); import and JIT warm-up are excluded",
                          data_sha256={name: split[3] for name, split in splits.items()},
                          versions=versions(np, jl),
                          settings={k: v for k, v in settings.items() if k != "early_stop_condition"})
            (directory / "result.json").write_text(json.dumps(result, indent=2, default=str) + "\n")
            if not np.isfinite(prediction).all():
                write_summary(directory, row, "invalid_test", str(selected["equation"]))
                print("selected formula is undefined on test data", flush=True)
                continue
            with (directory / "predictions.csv").open("w", newline="") as stream:
                writer = csv.writer(stream, lineterminator="\n")
                writer.writerow(["target", "prediction"])
                writer.writerows((repr(t), repr(p)) for t, p in zip(test_y.tolist(), prediction.tolist()))
            write_summary(directory, row, "ok", str(selected["equation"]), complexity, float(selected["loss"]),
                          validation_mse, search_s, time_to_target, "time_limit")
            print(f"{selected['equation']}  ({search_s:.1f} s, target after {time_to_target})", flush=True)
        except Exception as error:  # failed runs are kept with their reason
            write_summary(directory, row, "failed", f"{type(error).__name__}: {error}")
            print(f"failed: {error}", flush=True)
    copy_julia_project(args.output)


def microbenchmark(args, np, jl):
    """Evaluation speed of SymbolicRegression.jl on the true formulas, timed inside Julia."""
    jl.seval("using SymbolicRegression: Options, Node, eval_tree_array")
    jl.seval("const sr_bench_options = Options(binary_operators=[+, -, *, /], unary_operators=[cos])")
    jl.seval("const sr_x1 = Node{Float64}(feature=1); const sr_x2 = Node{Float64}(feature=2)")
    formulas = {  # feature order follows the CSV columns: projectile is (t, v0)
        "spring": ("2.5 * sr_x1 + 0.75", 5),
        "projectile": ("sr_x2 * sr_x1 - 4.905 * (sr_x1 * sr_x1)", 9),
        "oscillator": ("1.5 * cos(2.0 * sr_x1 + 0.3)", 8),
    }
    timer = jl.seval("""
        (tree, X, y, seconds) -> begin
            out, ok = eval_tree_array(tree, X, sr_bench_options)
            (ok && maximum(abs.(out .- y)) < 1e-9) || error("formula does not match the data")
            repeats = 0
            sink = 0.0
            started = time_ns()
            while time_ns() - started < seconds * 1e9
                for _ in 1:100
                    sink += eval_tree_array(tree, X, sr_bench_options)[1][end]
                end
                repeats += 100
            end
            (repeats, (time_ns() - started) / 1e9, sink)
        end""")
    with args.microbenchmark.open("w", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(["system", "problem", "nodes", "rows", "repeats", "seconds", "ns_per_row", "ns_per_node"])
        for problem, (expression, nodes) in formulas.items():
            x, y, _, _ = load(np, args.data, problem, "clean", "train")
            tree = jl.seval(expression)
            features = jl.seval("x -> Matrix{Float64}(permutedims(x))")(x)
            repeats, seconds, _ = timer(tree, features, jl.seval("collect")(y), args.micro_seconds)
            ns_per_row = seconds * 1e9 / (repeats * len(y))
            writer.writerow(["pysr", problem, nodes, len(y), repeats, f"{seconds:.6g}", f"{ns_per_row:.6g}",
                             f"{ns_per_row / nodes:.6g}"])
            print(f"PySR eval {problem}: {ns_per_row:.3g} ns per row", flush=True)


def main():
    args = arguments()
    configure_environment()
    if args.plan is None:
        pilot(args)
    else:
        benchmark(args)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, RuntimeError) as error:
        print(f"PySR run failed: {error}", file=sys.stderr)
        sys.exit(1)
