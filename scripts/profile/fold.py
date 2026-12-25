"""Folds `perf script -F ip,sym` output into stacks for a flame graph.

    python3 scripts/profile/fold.py OUTPUT.folded FILE.stacks...

Every line of OUTPUT is `outer;...;inner COUNT`: one call stack starting at Search::run, with
inlined functions (perf lists them as separate frames), and the number of samples with that
stack. Names are shortened for reading: no namespaces, arguments or template parameters;
standard-library frames are left out except at the top of a stack, and internal libm and malloc
names get one label. Samples outside Search::run (reading CSV files, writing results) are
counted under one frame.
"""

import re
import sys
from collections import Counter

ROOT = "Search::run"
OUTSIDE = "poza wyszukiwaniem"

LIBRARY = [
    (r"^(__cos_fma|__cos|cos|do_cos|do_sin\w*|reduce_sincos\w*|__branred)$", "cos (libm)"),
    (r"^(__sin_fma|__sin|sin)$", "sin (libm)"),
    (r"^(__ieee754_exp\w*|__exp\w*|exp\w*|__exp1\w*)$", "exp (libm)"),
    (r"^(__ieee754_log\w*|__log\w*|log\w*)$", "log (libm)"),
    (r"^(__ieee754_pow\w*|__pow\w*|pow\w*|checkint|specialcase)$", "pow (libm)"),
    (r"^_ZGV\w+_cos\w*$", "cos ×4 (libmvec)"),
    (r"^_ZGV\w+_sin\w*$", "sin ×4 (libmvec)"),
    (r"^_ZGV\w+_exp\w*$", "exp ×4 (libmvec)"),
    (r"^_ZGV\w+_log\w*$", "log ×4 (libmvec)"),
    (r"^(_?_?libc_)?(malloc\w*|free|_int_malloc|_int_free\w*|malloc_consolidate|unlink_chunk\w*|cfree|"
     r"tcache\w*|_int_realloc|realloc|operator new|operator delete|__libc_malloc\w*|__libc_free)$",
     "malloc/free"),
    (r"^(__memmove\w*|__memcpy\w*|memcpy|memmove|__memset\w*|memset|__memcmp\w*|memcmp)$", "memcpy/memcmp"),
]


def short_name(symbol):
    name = symbol.replace(" (inlined)", "").strip()
    name = re.sub(r"\+0x[0-9a-f]+$", "", name)
    name = re.sub(r"\s*\[clone [^\]]*\]", "", name)
    for pattern, label in LIBRARY:
        if re.match(pattern, name):
            return label
    name = re.sub(r"\{lambda\([^)]*\)#\d+\}", "lambda", name)
    name = name.replace("(anonymous namespace)::", "").replace("sr::", "").replace("detail::", "")
    name = re.sub(r"\[abi:\w+\]", "", name)
    depth, out = 0, []  # drop argument lists and template parameters
    for ch in name:
        if ch in "<(":
            depth += 1
        elif ch in ">)":
            depth -= 1
        elif depth == 0:
            out.append(ch)
    name = re.sub(r"\s*const$", "", "".join(out).strip())
    name = name.split(" ")[-1]  # return type in front of templated names
    # A lambda's call operator (inlined ones are just "operator()") is named after its owner.
    name = re.sub(r"(::)?lambda::operator$|^operator$", lambda m: "::lambda" if m.group(1) else "lambda", name)
    return name or "??"


def samples(path):
    """Yields stacks from perf script output, innermost frame first."""
    stack = []
    with open(path) as stream:
        for line in stream:
            line = line.strip()
            if not line:
                if stack:
                    yield stack
                stack = []
                continue
            parts = line.split(" ", 1)
            stack.append(parts[1] if len(parts) > 1 else "??")
    if stack:
        yield stack


def fold(stack):
    names = [short_name(s) for s in reversed(stack)]  # outermost first
    if ROOT not in names:
        return OUTSIDE
    names = names[names.index(ROOT):]
    kept = [n for i, n in enumerate(names) if i == len(names) - 1 or not n.startswith(("std::", "__"))]
    collapsed = []
    for n in kept:
        if not collapsed or collapsed[-1] != n:
            collapsed.append(n)
    return ";".join(collapsed)


def main():
    output, *files = sys.argv[1:]
    folded = Counter(fold(stack) for path in files for stack in samples(path))
    with open(output, "w") as stream:
        for stack, n in sorted(folded.items()):
            stream.write(f"{stack} {n}\n")
    total = sum(folded.values())
    inclusive, leaves = Counter(), Counter()
    for stack, n in folded.items():
        frames = stack.split(";")
        leaves[frames[-1]] += n
        for frame in set(frames):
            inclusive[frame] += n
    print(f"{output}: {total} samples, {len(folded)} stacks")
    print("self time:")
    for name, n in leaves.most_common(10):
        print(f"  {100 * n / total:5.1f}%  {name}")
    print("total time (with callees):")
    for name, n in inclusive.most_common(14):
        print(f"  {100 * n / total:5.1f}%  {name}")


if __name__ == "__main__":
    main()
