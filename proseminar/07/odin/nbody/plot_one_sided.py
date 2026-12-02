"""Plots comparing the one-sided MPI variants (fence assertions) with the
two-sided MPI version, for the naive and the Barnes-Hut n-body code.

For every results directory (default: results_naive and results_bh) it reads
results.csv and writes into that directory:

  <algo>_os_heatmap_<variant>.png  runtime ratio two-sided / one-sided variant
                                   for every workload (N, T) x rank count
                                   (>1 = the one-sided variant is faster)
  <algo>_os_runtime.png            runtime vs. ranks (log-log), one line per version
  <algo>_os_strong_scaling.png     speedup + efficiency, base = two-sided with 1 rank
  <algo>_os_difference.png         relative and absolute runtime difference of
                                   each one-sided variant to the two-sided version

Runtimes are the median over the repeated runs (robust against single outlier runs).

Usage: python3 plot_one_sided.py [DIR ...] [-N 5000] [-T 100]
"""

import argparse
import os
import sys

import matplotlib.pyplot as plt
import numpy as np
from matplotlib.ticker import FuncFormatter, NullLocator

from plot_mpi import (INK, INK_2, MUTED, load, log_seconds_axis, rank_axis,
                      ratio_heatmap)

# two-sided program per algorithm, the variants are <base>_one_sided<suffix>
ALGOS = {
    "naive": dict(base="nbody_mpi", name="naive"),
    "bh": dict(base="barnes-hut_mpi", name="Barnes-Hut"),
}

# (suffix, legend label, color, marker): fixed order, color follows the variant
VARIANTS = [
    ("_one_sided", "one-sided, no assertions", "#257de0", "s"),
    ("_one_sided_epoch", "one-sided, NOPRECEDE/NOSUCCEED", "#f47230", "^"),
    ("_one_sided_local", "one-sided, NOSTORE/NOPUT", "#00b894", "D"),
    ("_one_sided_all", "one-sided, all assertions", "#f2a600", "v"),
]
TWO_SIDED = ("two-sided (Allgatherv)", INK, "o")


def detect_algo(data):
    programs = {p for (p, _, _, _) in data}
    for algo, cfg in ALGOS.items():
        if cfg["base"] in programs:
            return algo
    sys.exit(f"no known two-sided program in {sorted(programs)}")


def series(data, prog, n, t):
    """ranks, median and std of the runtime of prog for workload (n, t)"""
    ranks = sorted(r for (p, r, b, s) in data if p == prog and b == n and s == t)
    times = [data[(prog, r, n, t)] for r in ranks]
    return (np.array(ranks), np.array([np.median(x) for x in times]),
            np.array([np.std(x) for x in times]))


def versions(data, cfg):
    """[(program, label, color, marker)] for the two-sided version and all present variants"""
    out = [(cfg["base"], *TWO_SIDED)]
    for suffix, label, color, marker in VARIANTS:
        prog = cfg["base"] + suffix
        if any(p == prog for (p, _, _, _) in data):
            out.append((prog, label, color, marker))
    return out


def save(fig, path):
    fig.tight_layout()
    fig.savefig(path, dpi=150)
    plt.close(fig)
    print(f"saved {path}")


# ---------- plots ----------

def heatmaps(data, cfg, algo, out_dir):
    base = cfg["base"]
    workloads = sorted({(b, s) for (p, _, b, s) in data if p == base})
    ranks = sorted({r for (p, r, _, _) in data if p == base})
    for prog, label, _, _ in versions(data, cfg)[1:]:
        ratio = np.full((len(workloads), len(ranks)), np.nan)
        for i, (b, s) in enumerate(workloads):
            for j, r in enumerate(ranks):
                if (base, r, b, s) in data and (prog, r, b, s) in data:
                    ratio[i, j] = np.median(data[(base, r, b, s)]) / np.median(data[(prog, r, b, s)])
        suffix = prog[len(base) + 1:]
        ratio_heatmap(ratio, workloads, ranks,
                      title=f"{cfg['name']}: {label} vs. two-sided",
                      cbar_label="speedup over two-sided (>1 = one-sided faster)",
                      out_png=os.path.join(out_dir, f"{algo}_os_heatmap_{suffix}.png"))


def runtime(data, cfg, algo, n, t, out_dir):
    fig, ax = plt.subplots(figsize=(8, 5))
    all_ranks = set()
    for prog, label, color, marker in versions(data, cfg):
        ranks, means, stds = series(data, prog, n, t)
        if len(ranks) == 0:
            continue
        all_ranks |= set(ranks)
        ax.errorbar(ranks, means, yerr=stds, color=color, marker=marker, lw=2, ms=7,
                    capsize=3, label=label)
    if not all_ranks:
        print(f"no results for N={n}, T={t}", file=sys.stderr)
        plt.close(fig)
        return
    rank_axis(ax, sorted(all_ranks))
    log_seconds_axis(ax)
    ax.set(ylabel="execution time [s]", title=f"{cfg['name']} runtime, N={n}, T={t}")
    ax.grid(True, which="major", alpha=0.6)
    ax.legend(frameon=False)
    save(fig, os.path.join(out_dir, f"{algo}_os_runtime.png"))


def strong_scaling(data, cfg, algo, n, t, out_dir):
    base_times = data.get((cfg["base"], 1, n, t))
    if not base_times:
        print(f"no two-sided 1-rank result for N={n}, T={t}", file=sys.stderr)
        return
    t1 = np.median(base_times)

    fig, (ax_s, ax_e) = plt.subplots(1, 2, figsize=(13, 5))
    all_ranks = set()
    for prog, label, color, marker in versions(data, cfg):
        ranks, means, _ = series(data, prog, n, t)
        if len(ranks) == 0:
            continue
        all_ranks |= set(ranks)
        speedup = t1 / means
        ax_s.plot(ranks, speedup, color=color, marker=marker, lw=2, ms=7, label=label)
        ax_e.plot(ranks, speedup / ranks, color=color, marker=marker, lw=2, ms=7)
    ranks = sorted(all_ranks)

    ax_s.plot(ranks, ranks, color=MUTED, lw=1.5, ls=":", label="ideal")
    rank_axis(ax_s, ranks)
    ax_s.set_yscale("log")
    ax_s.set_yticks(ranks, ranks)
    ax_s.yaxis.set_minor_locator(NullLocator())
    ax_s.set(ylabel="speedup vs. two-sided with 1 rank",
             title=f"{cfg['name']} strong scaling, N={n}, T={t}")
    ax_s.grid(True, alpha=0.6)
    ax_s.legend(frameon=False, fontsize=9)

    ax_e.axhline(1, color=MUTED, lw=1.5, ls=":")
    rank_axis(ax_e, ranks)
    ax_e.set(ylabel="parallel efficiency (speedup / ranks)", title="Parallel efficiency")
    ax_e.set_ylim(bottom=0)
    ax_e.grid(True, alpha=0.6)
    save(fig, os.path.join(out_dir, f"{algo}_os_strong_scaling.png"))


def difference(data, cfg, algo, n, t, out_dir):
    base_ranks, base_means, _ = series(data, cfg["base"], n, t)
    if len(base_ranks) == 0:
        return
    base_by_rank = dict(zip(base_ranks, base_means))

    fig, (ax_r, ax_a) = plt.subplots(1, 2, figsize=(13, 5))
    for prog, label, color, marker in versions(data, cfg)[1:]:
        ranks, means, _ = series(data, prog, n, t)
        keep = [i for i, r in enumerate(ranks) if r in base_by_rank]
        ranks, means = ranks[keep], means[keep]
        ref = np.array([base_by_rank[r] for r in ranks])
        ax_r.plot(ranks, 100 * (means - ref) / ref, color=color, marker=marker,
                  lw=2, ms=7, label=label)
        ax_a.plot(ranks, 1000 * (means - ref), color=color, marker=marker, lw=2, ms=7)

    for ax in (ax_r, ax_a):
        ax.axhline(0, color=INK_2, lw=1.2)
        rank_axis(ax, list(base_ranks))
        ax.grid(True, alpha=0.6)
    ax_r.yaxis.set_major_formatter(FuncFormatter(lambda v, _: f"{v:+g} %"))
    ax_r.set(ylabel="relative difference to two-sided (<0 = faster)",
             title=f"{cfg['name']} one-sided vs. two-sided, N={n}, T={t}")
    ax_a.set(ylabel="absolute difference to two-sided [ms] (<0 = faster)",
             title="Absolute difference")
    ax_r.legend(frameon=False, fontsize=9)
    save(fig, os.path.join(out_dir, f"{algo}_os_difference.png"))


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description="one-sided vs. two-sided MPI plots")
    ap.add_argument("dirs", nargs="*",
                    default=[os.path.join(here, "results_naive"), os.path.join(here, "results_bh")],
                    help="directories containing results.csv (plots are written there)")
    ap.add_argument("-N", type=int, default=5000, help="bodies for the line plots")
    ap.add_argument("-T", type=int, default=100, help="steps for the line plots")
    args = ap.parse_args()

    for d in args.dirs:
        data = load(os.path.join(d, "results.csv"))
        algo = detect_algo(data)
        cfg = ALGOS[algo]
        heatmaps(data, cfg, algo, d)
        runtime(data, cfg, algo, args.N, args.T, d)
        strong_scaling(data, cfg, algo, args.N, args.T, d)
        difference(data, cfg, algo, args.N, args.T, d)


if __name__ == "__main__":
    main()
