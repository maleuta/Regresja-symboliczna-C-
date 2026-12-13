# Dev tuning results (not test tasks)

Settings of the C++ search were chosen on separate data: `sr_generate DIR 777 --suite extended`
(data seed 777 instead of 20261019) and search seeds 100–105, 15 s per run, C++ only. Each
directory holds the `runs.csv` of one configuration (`sr_benchmark search ... --set NAME=VALUE`).
`scripts/plots/make_figures.py` reads `i1`, `i4x32`, `i8x32` for the islands figure.

| Directory | Settings (on top of the fast evaluator) | Seeds | Recovered |
|---|---|---|---|
| base | v1 settings | 100–102 | 48/81 |
| simp, p10, simp_p10, simp_p30 | simplification and/or parsimony 10 or 30 | 100–102 | 55, 56, 55, 52 |
| opt15, pop200 | + optimize 15% of offspring / population 200 | 100–102 | 57, 49 |
| bfgs, bfgs200, coord200, bfgs400 | optimizer and its budget | 100–102 | 54, 64, 62, 57 |
| b200p20, b200pop100 | parsimony 20 / population 100 with BFGS 200 | 100–102 | 55, 57 |
| confirm_base, confirm_final | v1 settings vs chosen v2 settings | 103–105 | 59, 60 |
| i1, i4x32, i8x32 | v2 settings with 1×64, 4×32, 8×32 islands | 100–105 | 116, 145, 144 /162 |
