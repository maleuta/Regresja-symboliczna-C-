"""Figures for the report and the slides, drawn from the saved benchmark results.

Both report/report.tex and presentation/slides_14_12.tex include the same PDF files from
report/figures/, so the charts are identical in both. Only aggregated results are read
(runs.csv, ecdf.csv, head_to_head.csv, microbenchmark_*.csv); all metrics were computed by
`sr_benchmark compare`, this script only draws them.

    UV_CACHE_DIR=.cache/uv uv venv --python 3.12 .venv-plots
    UV_CACHE_DIR=.cache/uv uv pip sync --python .venv-plots/bin/python scripts/plots/requirements.lock
    .venv-plots/bin/python scripts/plots/make_figures.py
"""

import csv
from pathlib import Path
from statistics import median

import matplotlib

matplotlib.use("pdf")
import matplotlib.pyplot as plt  # noqa: E402
from matplotlib.ticker import FuncFormatter  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
RESULTS = ROOT / "results"
OUT = ROOT / "report" / "figures"

# Results of the three iterations (v3 is the current version in results/benchmark, results/extended).
VERSIONS = {"v1": RESULTS / "v1", "v2": RESULTS / "v2", "v3": RESULTS / "v3"}
if (RESULTS / "extended" / "runs.csv").exists():  # iteration 4: the current results
    VERSIONS["v4"] = RESULTS
LATEST = list(VERSIONS)[-1]

# Colours checked for colour-vision deficiencies: older C++ version, current C++, PySR.
OLD, CPP, PYSR = "#84B9F3", "#1B64BE", "#F47230"
TEXT, MUTED, GRID = "#191919", "#666666", "#E6E6E6"

LAWS = ["ideal_gas", "lens", "energy", "coulomb", "range", "relativistic", "gaussian", "damped", "resonance"]
LAW_NAMES = {
    "ideal_gas": "gaz doskonały", "lens": "soczewka", "energy": "energia", "coulomb": "prawo Coulomba",
    "range": "zasięg rzutu", "relativistic": "masa relatyw.", "gaussian": "rozkład Gaussa",
    "damped": "drgania tłumione", "resonance": "rezonans",
}

# One size for every figure: it fits a slide column and half of the report text width.
WIDTH, HEIGHT = 3.4, 2.55

plt.rcParams.update({
    "font.family": "DejaVu Sans",
    "font.size": 7.5,
    "axes.edgecolor": GRID,
    "axes.labelcolor": MUTED,
    "axes.titlesize": 8,
    "axes.titleweight": "bold",
    "axes.titlecolor": TEXT,
    "axes.spines.top": False,
    "axes.spines.right": False,
    "xtick.color": MUTED,
    "ytick.color": TEXT,
    "xtick.major.size": 0,
    "ytick.major.size": 0,
    "legend.frameon": False,
    "legend.fontsize": 7,
    "pdf.fonttype": 42,
})


def comma(value, _position=None):
    """Polish decimal comma for tick labels."""
    text = f"{value:g}"
    return text.replace(".", ",")


SUPERSCRIPT = str.maketrans("-0123456789", "⁻⁰¹²³⁴⁵⁶⁷⁸⁹")


def p_value(p):
    """1,4·10⁻⁶ for small values, 0,47 otherwise."""
    if p >= 0.001:
        return comma(round(p, 2))
    mantissa, exponent = f"{p:.1e}".split("e")
    return f"{mantissa.replace('.', ',')}·10{str(int(exponent)).translate(SUPERSCRIPT)}"


def read_runs(path):
    with path.open(newline="") as stream:
        return list(csv.DictReader(stream))


def recovered_per_law(runs, system):
    counts = {law: 0 for law in LAWS}
    for row in runs:
        if row["system"] == system and row["recovered"] == "1":
            counts[row["problem"]] += 1
    return [counts[law] for law in LAWS]


def median_time_per_law(runs, system):
    """Median time to target over runs that recovered the law (as in summary.md)."""
    times = {law: [] for law in LAWS}
    for row in runs:
        if row["system"] == system and row["recovered"] == "1" and row["time_to_target_s"]:
            times[row["problem"]].append(float(row["time_to_target_s"]))
    return [median(times[law]) if times[law] else float("nan") for law in LAWS]


def total_recovered(runs, system):
    return sum(row["recovered"] == "1" for row in runs if row["system"] == system)


def head_to_head(path):
    with path.open(newline="") as stream:
        return {row["noise"]: row for row in csv.DictReader(stream)}


def figure():
    fig, ax = plt.subplots(figsize=(WIDTH, HEIGHT), layout="constrained")
    ax.grid(axis="x", color=GRID, linewidth=0.6)
    ax.set_axisbelow(True)
    return fig, ax


def legend_on_top(ax, columns):
    ax.legend(loc="lower left", bbox_to_anchor=(0, 1.0), ncols=columns, handlelength=1, handleheight=0.8,
              borderaxespad=0.2, columnspacing=1.2)


def save(fig, name):
    OUT.mkdir(parents=True, exist_ok=True)
    fig.savefig(OUT / f"{name}.pdf", metadata={"CreationDate": None})  # reproducible files
    plt.close(fig)
    print(f"report/figures/{name}.pdf")


def paired_bars(ax, cpp, pysr, cpp_label, cpp_colour=CPP):
    """Horizontal bars for the nine laws, the first law on top."""
    positions = list(range(len(LAWS)))[::-1]
    height = 0.36
    ax.barh([p + height / 2 + 0.02 for p in positions], cpp, height, color=cpp_colour, label=cpp_label)
    ax.barh([p - height / 2 - 0.02 for p in positions], pysr, height, color=PYSR, label="PySR")
    ax.set_yticks(positions, [LAW_NAMES[law] for law in LAWS])


def figure_laws(version):
    runs = read_runs(VERSIONS[version] / "extended" / "runs.csv")
    fig, ax = figure()
    paired_bars(ax, recovered_per_law(runs, "cpp"), recovered_per_law(runs, "pysr"), f"C++ {version}")
    ax.set_xlim(0, 15.5)
    ax.set_xticks([0, 5, 10, 15])
    ax.set_xlabel("odtworzono (z 15 zadań)")
    legend_on_top(ax, 2)
    save(fig, f"laws_{version}")


def figure_time_per_law(version):
    runs = read_runs(VERSIONS[version] / "extended" / "runs.csv")
    fig, ax = figure()
    paired_bars(ax, median_time_per_law(runs, "cpp"), median_time_per_law(runs, "pysr"), f"C++ {version}")
    ax.set_xscale("log")
    ax.set_xlim(0.05, 30)  # v4 solves the ideal gas law in under 0.1 s
    ax.set_xticks([0.1, 1, 10], ["0,1 s", "1 s", "10 s"])
    ax.set_xlabel("mediana czasu do celu (krócej = lepiej)")
    legend_on_top(ax, 2)
    save(fig, f"time_per_law_{version}")


def figure_iterations():
    totals = {v: read_runs(path / "extended" / "runs.csv") for v, path in VERSIONS.items()}
    cpp = [total_recovered(totals[v], "cpp") for v in VERSIONS]
    pysr = [total_recovered(totals[v], "pysr") for v in VERSIONS]
    fig, ax = plt.subplots(figsize=(WIDTH, HEIGHT), layout="constrained")
    ax.grid(axis="y", color=GRID, linewidth=0.6)
    ax.set_axisbelow(True)
    labels = [f"C++ {v}" for v in VERSIONS]
    bars = ax.bar(labels, cpp, width=0.5, color=[OLD] * (len(labels) - 1) + [CPP], label="C++")
    ax.bar_label(bars, padding=2, color=TEXT, fontsize=7.5)
    ax.axhspan(min(pysr), max(pysr), color=PYSR, alpha=0.18, linewidth=0)
    ax.axhline(sum(pysr) / len(pysr), color=PYSR, linewidth=1.4, linestyle="--")
    ax.text(0.5, max(pysr) + 1.2, f"PySR: {min(pysr)}–{max(pysr)} ({len(pysr)} pomiary)", color=TEXT, fontsize=7,
            ha="center")
    ax.set_ylim(90, 137)
    ax.set_ylabel("odtworzone trudniejsze prawa (z 135)")
    ax.tick_params(axis="x", colors=TEXT)
    ax.tick_params(axis="y", colors=MUTED)
    save(fig, "iterations_recovered")


def figure_duels():
    rows = {v: head_to_head(path / "extended" / "head_to_head.csv")["all"] for v, path in VERSIONS.items()}
    fig, ax = figure()
    versions = list(VERSIONS)[::-1]
    left = [0] * len(versions)
    parts = [("cpp_wins", CPP, "wygrywa C++", "white"), ("ties", "#B5B5B5", "remis", None),
             ("pysr_wins", PYSR, "wygrywa PySR", "white")]
    for key, colour, label, text_colour in parts:
        values = [int(rows[v][key]) for v in versions]
        bars = ax.barh(versions, values, left=left, height=0.55, color=colour, label=label,
                       edgecolor="white", linewidth=1)
        if text_colour:
            ax.bar_label(bars, label_type="center", color=text_colour, fontsize=7.5, fontweight="bold")
        left = [a + b for a, b in zip(left, values)]
    for y, v in enumerate(versions):
        p = float(rows[v]["p"])
        verdict = "C++ lepszy" if p < 0.05 and int(rows[v]["cpp_wins"]) > int(rows[v]["pysr_wins"]) else \
                  "PySR lepszy" if p < 0.05 else "remis"
        ax.text(137, y, f"{verdict}\np = {p_value(p)}", va="center", fontsize=6.5, color=MUTED)
    ax.set_xlim(0, 135)
    ax.set_xticks([0, 45, 90, 135])
    ax.set_xlabel("pojedynki z PySR (135 zadań)")
    legend_on_top(ax, 3)
    save(fig, "iterations_duels")


def read_ecdf(path):
    curves = {"cpp": [], "pysr": []}
    with path.open(newline="") as stream:
        for row in csv.DictReader(stream):
            curves[row["system"]].append((float(row["time_to_target_s"]), 100 * float(row["fraction"])))
    return curves


def figure_ecdf():
    curves = read_ecdf(VERSIONS[LATEST] / "extended" / "ecdf.csv")
    fig, ax = figure()
    ax.grid(axis="both", color=GRID, linewidth=0.6)
    for system, colour, label in [("cpp", CPP, f"C++ {LATEST}"), ("pysr", PYSR, "PySR")]:
        points = curves[system]
        xs = [0.005] + [t for t, _ in points] + [60]
        ys = [0] + [f for _, f in points] + [points[-1][1]]
        ax.step(xs, ys, where="post", color=colour, linewidth=1.6,
                label=f"{label}: {comma(round(points[-1][1]))}% po 60 s")
    ax.set_xscale("log")
    ax.set_xlim(0.01, 60)
    ax.set_ylim(0, 100)
    ax.set_xticks([0.01, 0.1, 1, 10, 60], ["0,01 s", "0,1 s", "1 s", "10 s", "60 s"])
    ax.tick_params(axis="y", colors=MUTED)
    ax.set_xlabel("czas od startu wyszukiwania")
    ax.set_ylabel("rozwiązane zadania [%]")
    legend_on_top(ax, 2)
    save(fig, f"ecdf_{LATEST}")


def read_micro(path):
    with path.open(newline="") as stream:
        return {row["problem"]: float(row["ns_per_row"]) for row in csv.DictReader(stream)}


def figure_microbenchmark():
    problems = ["spring", "projectile", "oscillator"]
    names = {"spring": "sprężyna", "projectile": "rzut pionowy", "oscillator": "oscylator"}
    series = [
        ("C++ v1", OLD, read_micro(VERSIONS["v1"] / "benchmark" / "microbenchmark_cpp.csv")),
        ("C++ v2/v3", CPP, read_micro(VERSIONS["v2"] / "benchmark" / "microbenchmark_cpp.csv")),
        ("PySR (Julia)", PYSR, read_micro(VERSIONS["v2"] / "benchmark" / "microbenchmark_pysr.csv")),
    ]
    if "v4" in VERSIONS:
        series[1] = ("C++ v2/v3", "#519CED", series[1][2])
        series.insert(2, ("C++ v4", CPP, read_micro(VERSIONS["v4"] / "benchmark" / "microbenchmark_cpp.csv")))
        # PySR from the same run as C++ v4, so both were measured under the same machine conditions.
        series[3] = ("PySR (Julia)", PYSR, read_micro(VERSIONS["v4"] / "benchmark" / "microbenchmark_pysr.csv"))
    fig, ax = figure()
    positions = list(range(len(problems)))[::-1]
    height = 0.8 / len(series) - 0.02
    for k, (label, colour, values) in enumerate(series):
        offset = ((len(series) - 1) / 2 - k) * (height + 0.02)
        bars = ax.barh([p + offset for p in positions], [values[p] for p in problems], height, color=colour, label=label)
        ax.bar_label(bars, labels=[comma(round(values[p], 1)) for p in problems], padding=2, fontsize=6.5, color=MUTED)
    ax.set_yticks(positions, [names[p] for p in problems])
    ax.set_xlim(0, 40)
    ax.set_xlabel("ns na wiersz danych (krócej = szybciej)")
    legend_on_top(ax, len(series) if len(series) <= 3 else 2)
    save(fig, "microbenchmark")


def figure_islands():
    configs = [("1 populacja × 64", "i1"), ("4 wyspy × 32", "i4x32"), ("8 wysp × 32", "i8x32")]
    values = []
    for _, name in configs:
        runs = read_runs(RESULTS / "dev" / name / "runs.csv")
        values.append(sum(row["recovered"] == "1" for row in runs))
    fig, ax = figure()
    positions = list(range(len(configs)))[::-1]
    bars = ax.barh(positions, values, 0.5, color=[OLD, CPP, CPP])
    ax.bar_label(bars, padding=2, fontsize=7.5, color=TEXT)
    ax.set_yticks(positions, [label for label, _ in configs])
    ax.set_xlim(0, 175)
    ax.set_xticks([0, 50, 100, 150])
    ax.set_xlabel("odtworzono (z 162 prób, dane deweloperskie)")
    save(fig, "islands_dev")



def figure_throughput():
    """Loss evaluations per second per law (best of the interleaved rounds), v3 against v4."""
    rates = {}
    with (RESULTS / "profile" / "throughput.csv").open(newline="") as stream:
        for row in csv.DictReader(stream):
            key = (row["label"], row["law"])
            rates[key] = max(rates.get(key, 0), int(row["evaluations"]) / float(row["search_s"]) / 1000)
    series = [("v3", OLD, "C++ v3"), ("v4-scalar", "#519CED", "v4 bez libmvec"), ("v4", CPP, "C++ v4")]
    fig, ax = figure()
    positions = list(range(len(LAWS)))[::-1]
    height = 0.27
    for k, (label, colour, name) in enumerate(series):
        offset = (1 - k) * (height + 0.02)
        values = [rates[(label, law)] for law in LAWS]
        bars = ax.barh([p + offset for p in positions], values, height, color=colour, label=name)
        if label == "v4":
            speedups = [f"×{rates[('v4', law)] / rates[('v3', law)]:.1f}".replace(".", ",") for law in LAWS]
            ax.bar_label(bars, labels=speedups, padding=2, fontsize=6.5, color=TEXT)
    ax.set_yticks(positions, [LAW_NAMES[law] for law in LAWS])
    ax.set_xlim(0, 700)
    ax.set_xticks([0, 200, 400, 600])
    ax.set_xlabel("tys. ocen straty na sekundę (więcej = szybciej)")
    legend_on_top(ax, 3)
    save(fig, "throughput_v4")

# ---------------------------------------------------------------- flame graphs

# Frame categories of the profile: the three bottlenecks found in v3 and the arithmetic itself.
FLAME_CATEGORIES = [
    ("arithmetic loops (+ − × /)", "#1B64BE", "white"),
    ("inf/NaN check per node", "#F47230", TEXT),
    ("tree copy per constant trial", "#00B894", TEXT),
    ("math (cos, exp, sin, …)", "#F2A600", TEXT),
]
FLAME_OTHER = ("#E3E3E3", TEXT)
# Frames kept in the drawing (perf names -> labels); the time of other frames goes to the parent.
FLAME_FRAMES = {
    "Search::run": "search (Search::run)",
    "Search::cycle": "evolution cycle: tournament, offspring",
    "optimize_constants": "constant optimization (BFGS)",
    "optimize_constant_values": "constant optimization (BFGS)",
    "loss_of": "loss (MSE)",
    "map_unary": "unary loops",
    "HallOfFame::refine": "hall of fame refinement",
    "Search::train_loss": "train_loss",
    "Evaluator::predict": "Evaluator::predict",
    "Evaluator::run": "Evaluator::run",
    "require_finite": "require_finite: inf/NaN",
    "nonfinite": "inf/NaN in the same loop",
    "Expression::with_constants": "with_constants: tree copy",
    "malloc/free": "malloc/free",
    "simplify": "simplify",
    "Search::migrate": "migration",
}
ARITHMETIC = "loops + − × /"


def flame_frames(stack):
    """Keeps the meaningful frames of one folded stack, renamed for the drawing."""
    kept, previous = [], None
    for frame in stack.split(";"):
        if frame in FLAME_FRAMES:
            name = FLAME_FRAMES[frame]
        elif "(libm" in frame or "libmvec" in frame:
            name = frame
        elif frame in ("Variation::violation", "Variation::admissible"):
            name = "constraint check"
        elif frame.startswith("Variation::"):
            name = "mutation, crossover"
        elif frame in ("lambda", "Evaluator::predict::lambda", "Evaluator::run::lambda") and \
                previous in ("Evaluator::predict", "Evaluator::run"):
            name = ARITHMETIC
        else:
            name = None
        previous = frame
        if name and (not kept or kept[-1] != name):
            kept.append(name)
    return kept


def flame_category(path):
    """Category index of a frame given its stack from the root, or None."""
    name = path[-1]
    if any(frame.startswith("with_constants") for frame in path):
        return 2
    if "(libm" in name or "libmvec" in name or name == "unary loops":
        return 3
    if "inf/NaN" in name:
        return 1
    if name == ARITHMETIC:
        return 0
    return None


def read_folded(path):
    tree = {"count": 0, "children": {}}
    with path.open() as stream:
        for line in stream:
            stack, count = line.rstrip("\n").rsplit(" ", 1)
            node = tree
            node["count"] += int(count)
            for frame in flame_frames(stack):
                node = node["children"].setdefault(frame, {"count": 0, "children": {}})
                node["count"] += int(count)
    return tree


def figure_flame(label, title):
    """Flame graph turned on its side: each column is one level of calls (the root on the left,
    callees to the right) and the height of a box is its share of CPU time, so the labels run
    horizontally across the full column width."""
    import textwrap

    tree = read_folded(RESULTS / "profile" / f"{label}.folded")
    total = tree["count"]
    boxes = []

    def collect(node, name, path, y, depth):
        share = node["count"] / total
        if share < 0.004:
            return
        boxes.append((name, path, y, share, depth))
        child_y = y
        for child_name, child in sorted(node["children"].items(), key=lambda item: -item[1]["count"]):
            collect(child, child_name, path + [child_name], child_y, depth + 1)
            child_y += child["count"] / total

    y = 0.0
    for name, child in sorted(tree["children"].items(), key=lambda item: -item[1]["count"]):
        collect(child, name, [name], y, 0)
        y += child["count"] / total
    levels = max(depth for _, _, _, share, depth in boxes if share >= 0.01) + 1

    fig, ax = plt.subplots(figsize=(7.0, 3.55), layout="constrained")
    line = 0.036  # share of the height taken by one line of text
    column_chars = int(13.2 * 7.0 / levels)
    for name, path, y, share, depth in boxes:
        category = flame_category(path)
        colour, ink = (FLAME_CATEGORIES[category][1], FLAME_CATEGORIES[category][2]) if category is not None \
            else FLAME_OTHER
        ax.add_patch(plt.Rectangle((depth, 1 - y - share), 0.97, share, facecolor=colour, edgecolor="white",
                                   linewidth=0.8))
        if depth >= levels:
            continue
        lines = int(share / line + 0.2)
        if lines == 0:
            continue
        percent = f"{100 * share:.0f}%" if share >= 0.01 else f"{100 * share:.1f}%"
        # Break long names after "::" rather than inside a word.
        wrapped = [part.replace(":: ", "::") for part in textwrap.wrap(name.replace("::", ":: "), column_chars)] or [name]
        if lines >= len(wrapped) + 1:
            text = "\n".join(wrapped + [percent])
        elif lines >= len(wrapped):
            text = "\n".join(wrapped[:-1] + [f"{wrapped[-1]}  {percent}"]) if len(wrapped[-1]) + len(percent) + 2 <= column_chars \
                else "\n".join(wrapped)
        else:
            first = f"{name}  {percent}"
            text = first if len(first) <= column_chars else name[: column_chars - 1] + "…"
            if lines > 1 and len(wrapped) > 1:
                text = "\n".join(wrapped[: lines - 1] + [wrapped[lines - 1][: column_chars - 1] + "…"])
        ax.text(depth + 0.04, 1 - y - share / 2, text, va="center", ha="left", fontsize=7.3, color=ink,
                linespacing=1.1)
    ax.set_xlim(0, levels)
    ax.set_ylim(0, 1)
    ax.set_xticks([d + 0.485 for d in range(levels)], [f"level {d + 1}" for d in range(levels)])
    ax.set_yticks([])
    ax.tick_params(axis="both", colors=MUTED, labelsize=7)
    for side in ("left", "bottom"):
        ax.spines[side].set_visible(False)
    ax.set_xlabel(f"{title}: calls from left (caller) to right (callee); box height = share of CPU time "
                  f"({total / 1000:.0f}k perf samples, 9 laws × 5 s)", fontsize=7)
    handles = [plt.Rectangle((0, 0), 1, 1, facecolor=c) for _, c, _ in FLAME_CATEGORIES]
    ax.legend(handles, [n for n, _, _ in FLAME_CATEGORIES], loc="lower left", bbox_to_anchor=(0, 1.0), ncols=4,
              handlelength=1, handleheight=0.8, borderaxespad=0.2, columnspacing=1.0, fontsize=7)
    save(fig, f"flame_{label}")


def main():
    for version in VERSIONS:
        figure_laws(version)
    for version in {"v3", LATEST}:  # iteration 3 in the report, the latest everywhere
        figure_time_per_law(version)
    figure_iterations()
    figure_duels()
    figure_ecdf()
    figure_microbenchmark()
    figure_islands()
    figure_flame("v3", "v3")
    figure_flame("v4", "v4")
    figure_throughput()


if __name__ == "__main__":
    main()
