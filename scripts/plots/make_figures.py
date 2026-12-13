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
VERSIONS = {"v1": RESULTS / "v1", "v2": RESULTS / "v2", "v3": RESULTS}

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
    fig.savefig(OUT / f"{name}.pdf")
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


def figure_time_per_law():
    runs = read_runs(VERSIONS["v3"] / "extended" / "runs.csv")
    fig, ax = figure()
    paired_bars(ax, median_time_per_law(runs, "cpp"), median_time_per_law(runs, "pysr"), "C++ v3")
    ax.set_xscale("log")
    ax.set_xlim(0.1, 30)
    ax.set_xticks([0.1, 1, 10], ["0,1 s", "1 s", "10 s"])
    ax.set_xlabel("mediana czasu do celu (krócej = lepiej)")
    legend_on_top(ax, 2)
    save(fig, "time_per_law_v3")


def figure_iterations():
    totals = {v: read_runs(path / "extended" / "runs.csv") for v, path in VERSIONS.items()}
    cpp = [total_recovered(totals[v], "cpp") for v in VERSIONS]
    pysr = [total_recovered(totals[v], "pysr") for v in VERSIONS]
    fig, ax = plt.subplots(figsize=(WIDTH, HEIGHT), layout="constrained")
    ax.grid(axis="y", color=GRID, linewidth=0.6)
    ax.set_axisbelow(True)
    labels = [f"C++ {v}" for v in VERSIONS]
    bars = ax.bar(labels, cpp, width=0.5, color=[OLD, OLD, CPP], label="C++")
    ax.bar_label(bars, padding=2, color=TEXT, fontsize=7.5)
    ax.axhspan(min(pysr), max(pysr), color=PYSR, alpha=0.18, linewidth=0)
    ax.axhline(sum(pysr) / len(pysr), color=PYSR, linewidth=1.4, linestyle="--")
    ax.text(0.5, max(pysr) + 1.2, f"PySR: {min(pysr)}–{max(pysr)} (trzy pomiary)", color=TEXT, fontsize=7,
            ha="center")
    ax.set_ylim(90, 135)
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
    curves = read_ecdf(VERSIONS["v3"] / "extended" / "ecdf.csv")
    fig, ax = figure()
    ax.grid(axis="both", color=GRID, linewidth=0.6)
    for system, colour, label in [("cpp", CPP, "C++ v3"), ("pysr", PYSR, "PySR")]:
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
    save(fig, "ecdf_v3")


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
    fig, ax = figure()
    positions = list(range(len(problems)))[::-1]
    height = 0.25
    for k, (label, colour, values) in enumerate(series):
        offset = (1 - k) * (height + 0.03)
        bars = ax.barh([p + offset for p in positions], [values[p] for p in problems], height, color=colour, label=label)
        ax.bar_label(bars, labels=[comma(round(values[p], 1)) for p in problems], padding=2, fontsize=6.5, color=MUTED)
    ax.set_yticks(positions, [names[p] for p in problems])
    ax.set_xlim(0, 40)
    ax.set_xlabel("ns na wiersz danych (krócej = szybciej)")
    legend_on_top(ax, 3)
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


def main():
    for version in VERSIONS:
        figure_laws(version)
    figure_time_per_law()
    figure_iterations()
    figure_duels()
    figure_ecdf()
    figure_microbenchmark()
    figure_islands()


if __name__ == "__main__":
    main()
