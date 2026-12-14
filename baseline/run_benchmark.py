"""36-run comparison harness: C++23 sr_search vs PySR across 3 problems x 2 variants x 3 seeds."""

import argparse
import csv
import hashlib
import importlib.metadata
import json
import math
import os
from pathlib import Path
import platform
import subprocess
import sys
import time


PROBLEMS = {
    "spring": [],
    "projectile": [],
    "oscillator": ["cos"],
}


def parse_args():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data", type=Path, default=Path("artifacts/data"))
    parser.add_argument("--output", type=Path, default=Path("artifacts/benchmark"))
    parser.add_argument("--sr-search", type=Path, default=None, help="Path to sr_search binary")
    parser.add_argument("--budget", type=float, default=90.0, help="Search time budget in seconds")
    parser.add_argument("--seeds", default="0,1,2")
    parser.add_argument("--problems", default="spring,projectile,oscillator")
    parser.add_argument("--variants", default="clean,noisy")
    parser.add_argument("--engines", default="cpp,pysr")
    parser.add_argument("--skip-existing", action="store_true")
    args = parser.parse_args()
    if not math.isfinite(args.budget) or args.budget <= 0:
        parser.error("--budget must be positive")
    return args


def find_sr_search(explicit: Path | None) -> Path:
    if explicit is not None:
        if not explicit.is_file():
            raise FileNotFoundError(f"sr_search not found: {explicit}")
        return explicit
    for candidate in [
        Path("build-gcc/sr_search.exe"),
        Path("build-rel/sr_search.exe"),
        Path("build/sr_search.exe"),
        Path("build/sr_search"),
    ]:
        if candidate.is_file():
            return candidate
    raise FileNotFoundError("Could not locate sr_search binary; pass --sr-search")


def load_csv(path: Path):
    import numpy as np

    with path.open(newline="") as stream:
        reader = csv.DictReader(stream)
        names = reader.fieldnames
        if not names or len(names) < 2 or names[-1] != "y" or len(set(names)) != len(names):
            raise ValueError(f"Invalid dataset header: {path}")
        rows = list(reader)
        if not rows or any(set(row) != set(names) or None in row.values() for row in rows):
            raise ValueError(f"Empty or malformed dataset: {path}")
        x = np.array([[float(row[name]) for name in names[:-1]] for row in rows], dtype=np.float64)
        y = np.array([float(row["y"]) for row in rows], dtype=np.float64)
    if not np.isfinite(x).all() or not np.isfinite(y).all():
        raise ValueError(f"Nonfinite dataset values: {path}")
    return x, y, names[:-1], hashlib.sha256(path.read_bytes()).hexdigest()


def run_cpp(sr_search: Path, data_dir: Path, out_dir: Path, problem: str, variant: str, seed: int, budget: float):
    run_dir = out_dir / "runs" / f"cpp_{problem}_{variant}_s{seed}"
    run_dir.mkdir(parents=True, exist_ok=True)
    result_path = run_dir / "result.json"
    train = data_dir / f"{problem}_{variant}_train.csv"
    val = data_dir / f"{problem}_{variant}_validation.csv"
    test = data_dir / f"{problem}_{variant}_test.csv"
    unary = ",".join(PROBLEMS[problem])

    cmd = [
        str(sr_search),
        str(train),
        str(val),
        str(test),
        "--seed",
        str(seed),
        "--iterations",
        "1000000",
        "--time",
        str(budget),
        "--population",
        "64",
        "--binary",
        "+,-,*,/",
        "--unary",
        unary,
        "--max-size",
        "20",
        "--max-depth",
        "8",
        "--output",
        str(run_dir),
    ]
    base_record = {
        "engine": "sr-cpp",
        "problem": problem,
        "variant": variant,
        "seed": seed,
        "budget_s": budget,
        "status": "failed",
        "startup_s": 0.0,
        "warmup_s": 0.0,
        "search_s": None,
        "complexity": None,
        "train_loss": None,
        "validation_loss": None,
        "test_loss": None,
        "equation": None,
        "error": None,
    }
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=budget + 60.0)
        (run_dir / "stdout.log").write_text(proc.stdout, encoding="utf-8")
        (run_dir / "stderr.log").write_text(proc.stderr, encoding="utf-8")
        if proc.returncode != 0 or not result_path.is_file():
            base_record["error"] = f"exit={proc.returncode}: {proc.stderr.strip()}"
            return base_record
        data = json.loads(result_path.read_text(encoding="utf-8"))
        base_record.update(
            {
                "status": "ok" if data.get("test_loss") is not None else "failed",
                "search_s": data.get("search_s"),
                "complexity": data.get("complexity"),
                "train_loss": data.get("train_loss"),
                "validation_loss": data.get("validation_loss"),
                "test_loss": data.get("test_loss"),
                "equation": data.get("equation"),
            }
        )
        return base_record
    except Exception as exc:
        base_record["error"] = str(exc)
        return base_record


def run_pysr_suite(root: Path, data_dir: Path, out_dir: Path, problems: list[str], variants: list[str], seeds: list[int], budget: float, skip_existing: bool):
    os.environ["JULIA_DEPOT_PATH"] = str(root / ".tools/julia-depot")
    os.environ["PYTHON_JULIAPKG_PROJECT"] = str(root / ".tools/julia-project")
    for variable in ["JULIA_NUM_THREADS", "OPENBLAS_NUM_THREADS", "OMP_NUM_THREADS", "MKL_NUM_THREADS"]:
        os.environ[variable] = "1"

    print("Importing PySR/Julia (1 thread)...", flush=True)
    t0 = time.perf_counter()
    from pysr import PySRRegressor, jl
    import numpy as np

    startup_s = time.perf_counter() - t0
    versions = dict(
        python=platform.python_version(),
        pysr=importlib.metadata.version("pysr"),
        numpy=np.__version__,
        julia=str(jl.seval("string(VERSION)")),
        symbolic_regression=str(jl.seval("string(Base.pkgversion(SymbolicRegression))")),
    )
    print(f"PySR imported in {startup_s:.2f}s (Julia {versions['julia']}, SR {versions['symbolic_regression']})", flush=True)

    warmups = {}
    records = []

    for problem in problems:
        unary = PROBLEMS[problem]
        op_key = tuple(unary)
        if op_key not in warmups:
            warm_dir = out_dir / "runs" / f"pysr_warmup_{'_'.join(unary) or 'none'}"
            warm_dir.mkdir(parents=True, exist_ok=True)
            train_x, train_y, names, _ = load_csv(data_dir / f"{problem}_clean_train.csv")
            print(f"Warming up PySR Float64 JIT for unary={unary}...", flush=True)
            tw = time.perf_counter()
            warm = PySRRegressor(
                binary_operators=["+", "-", "*", "/"],
                unary_operators=unary,
                populations=1,
                population_size=32,
                ncycles_per_iteration=50,
                maxsize=20,
                maxdepth=8,
                precision=64,
                parallelism="serial",
                deterministic=True,
                random_state=0,
                batching=False,
                warm_start=False,
                progress=False,
                verbosity=0,
                niterations=1,
                output_directory=str(warm_dir / "equations"),
                run_id="warmup",
            )
            warm.fit(train_x[:16], train_y[:16], variable_names=names)
            warmups[op_key] = time.perf_counter() - tw
            print(f"Warmup done in {warmups[op_key]:.2f}s", flush=True)

        for variant in variants:
            train_x, train_y, names, train_hash = load_csv(data_dir / f"{problem}_{variant}_train.csv")
            val_x, val_y, _, val_hash = load_csv(data_dir / f"{problem}_{variant}_validation.csv")
            test_x, test_y, _, test_hash = load_csv(data_dir / f"{problem}_{variant}_test.csv")

            for seed in seeds:
                run_dir = out_dir / "runs" / f"pysr_{problem}_{variant}_s{seed}"
                run_dir.mkdir(parents=True, exist_ok=True)
                result_path = run_dir / "result.json"
                if skip_existing and result_path.is_file():
                    records.append(json.loads(result_path.read_text(encoding="utf-8")))
                    continue

                record = {
                    "engine": "pysr",
                    "problem": problem,
                    "variant": variant,
                    "seed": seed,
                    "budget_s": budget,
                    "status": "failed",
                    "startup_s": startup_s,
                    "warmup_s": warmups[op_key],
                    "search_s": None,
                    "complexity": None,
                    "train_loss": None,
                    "validation_loss": None,
                    "test_loss": None,
                    "equation": None,
                    "error": None,
                    "versions": versions,
                    "data_sha256": dict(train=train_hash, validation=val_hash, test=test_hash),
                }
                print(f"[pysr] {problem} {variant} seed={seed} (budget {budget}s)...", flush=True)
                try:
                    model = PySRRegressor(
                        binary_operators=["+", "-", "*", "/"],
                        unary_operators=unary,
                        populations=1,
                        population_size=32,
                        ncycles_per_iteration=50,
                        maxsize=20,
                        maxdepth=8,
                        precision=64,
                        parallelism="serial",
                        deterministic=True,
                        random_state=seed,
                        batching=False,
                        warm_start=False,
                        progress=False,
                        verbosity=0,
                        niterations=1000000,
                        timeout_in_seconds=budget,
                        output_directory=str(run_dir / "equations"),
                        run_id=f"{problem}_{variant}_s{seed}",
                    )
                    ts = time.perf_counter()
                    model.fit(train_x, train_y, variable_names=names)
                    search_s = time.perf_counter() - ts
                    record["search_s"] = search_s

                    candidates = []
                    for index, row in model.equations_.iterrows():
                        prediction = np.asarray(model.predict(val_x, index=int(index)), dtype=np.float64)
                        if not np.isfinite(prediction).all():
                            continue
                        with np.errstate(over="ignore", invalid="ignore"):
                            err = float(np.mean((prediction - val_y) ** 2))
                        if math.isfinite(err):
                            candidates.append((err, int(row["complexity"]), int(index)))
                    if not candidates:
                        raise RuntimeError("No candidate has finite validation predictions")
                    val_mse, complexity, index = min(candidates)
                    test_pred = np.asarray(model.predict(test_x, index=index), dtype=np.float64)
                    with np.errstate(over="ignore", invalid="ignore"):
                        test_mse = float(np.mean((test_pred - test_y) ** 2))
                    if not np.isfinite(test_pred).all() or not math.isfinite(test_mse):
                        raise RuntimeError("Validation-selected formula is invalid on test data")
                    selected = model.equations_.loc[index]
                    model.equations_[["equation", "loss", "complexity"]].to_csv(run_dir / "equations.csv", index=False)
                    record.update(
                        {
                            "status": "ok",
                            "complexity": complexity,
                            "train_loss": float(selected["loss"]),
                            "validation_loss": val_mse,
                            "test_loss": test_mse,
                            "equation": str(selected["equation"]),
                        }
                    )
                except Exception as exc:
                    record["error"] = str(exc)

                result_path.write_text(json.dumps(record, indent=2, allow_nan=False) + "\n", encoding="utf-8")
                records.append(record)
    return records


def main():
    args = parse_args()
    root = Path(__file__).resolve().parents[1]
    args.output.mkdir(parents=True, exist_ok=True)
    problems = [p.strip() for p in args.problems.split(",") if p.strip()]
    variants = [v.strip() for v in args.variants.split(",") if v.strip()]
    seeds = [int(s.strip()) for s in args.seeds.split(",") if s.strip()]
    engines = [e.strip() for e in args.engines.split(",") if e.strip()]

    all_records = []
    if "cpp" in engines:
        sr_search = find_sr_search(args.sr_search)
        for problem in problems:
            for variant in variants:
                for seed in seeds:
                    run_json = args.output / "runs" / f"cpp_{problem}_{variant}_s{seed}" / "result.json"
                    if args.skip_existing and run_json.is_file():
                        data = json.loads(run_json.read_text(encoding="utf-8"))
                        all_records.append(
                            {
                                "engine": "sr-cpp",
                                "problem": problem,
                                "variant": variant,
                                "seed": seed,
                                "budget_s": args.budget,
                                "status": "ok" if data.get("test_loss") is not None else "failed",
                                "startup_s": 0.0,
                                "warmup_s": 0.0,
                                "search_s": data.get("search_s"),
                                "complexity": data.get("complexity"),
                                "train_loss": data.get("train_loss"),
                                "validation_loss": data.get("validation_loss"),
                                "test_loss": data.get("test_loss"),
                                "equation": data.get("equation"),
                                "error": None,
                            }
                        )
                        continue
                    print(f"[sr-cpp] {problem} {variant} seed={seed} (budget {args.budget}s)...", flush=True)
                    rec = run_cpp(sr_search, args.data, args.output, problem, variant, seed, args.budget)
                    all_records.append(rec)

    if "pysr" in engines:
        all_records.extend(run_pysr_suite(root, args.data, args.output, problems, variants, seeds, args.budget, args.skip_existing))

    fields = [
        "engine", "problem", "variant", "seed", "budget_s", "status",
        "startup_s", "warmup_s", "search_s", "complexity",
        "train_loss", "validation_loss", "test_loss", "equation", "error",
    ]
    csv_path = args.output / "summary.csv"
    with csv_path.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.DictWriter(stream, fieldnames=fields, extrasaction="ignore")
        writer.writeheader()
        writer.writerows(all_records)
    (args.output / "summary.json").write_text(json.dumps(all_records, indent=2) + "\n", encoding="utf-8")
    print(f"\nSaved {len(all_records)} runs to {csv_path}")


if __name__ == "__main__":
    main()
