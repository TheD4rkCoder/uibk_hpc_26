"""Compare the uniform MPI version with its load-imbalance variant (bodies
generated in one corner, -DLOAD_IMBALANCE), for naive or Barnes-Hut.

Reads one or more CSVs produced by parse_results.py and writes, next to the
first CSV:

  <algo>_load_imbalance_scaling.png  for one workload (N, T): runtime,
                                     strong-scaling speedup and parallel
                                     efficiency vs. ranks, both variants.
                                     Speedup is relative to each variant's own
                                     1-rank run.
  <algo>_load_imbalance_ratio.png    heatmap of runtime(corner) / runtime(uniform)
                                     for every workload x rank count

Usage: python3 plot_load_imbalance.py [csv ...] [--algo naive|bh] [-N 5000] [-T 100] [--out-dir DIR]
       --algo is detected from the CSV if omitted
"""

import sys

import matplotlib.pyplot as plt
import numpy as np
from matplotlib.ticker import NullLocator

from plot_mpi import (ALGOS, BLUE, DIVERGING, INK, MUTED, ORANGE, common_args, detect_algo,
                      load_all, log_seconds_axis, out_path, rank_axis, ratio_heatmap,
                      workload_series)


def scaling(data, cfg, n, t, out_png):
    variants = [
        (cfg["mpi"], "uniform", BLUE, "o-", 10),
        (cfg["imbalance"], "corner (load imbalance)", ORANGE, "s--", -16),
    ]
    fig, (ax_t, ax_s, ax_e) = plt.subplots(1, 3, figsize=(17, 4.8))
    all_ranks = set()

    for prog, label, color, fmt, label_dy in variants:
        ranks, means, stds = workload_series(data, prog, n, t)
        if len(ranks) == 0:
            print(f"no {prog} results for N={n}, T={t}", file=sys.stderr)
            continue
        all_ranks.update(ranks)
        if ranks[0] != 1:
            print(f"{prog}: no 1-rank run, speedup relative to {ranks[0]} ranks",
                  file=sys.stderr)
        speedup = means[0] / means * ranks[0]
        efficiency = speedup / ranks

        ax_t.errorbar(ranks, means, yerr=stds, fmt=fmt, color=color, lw=2, ms=7,
                      capsize=3, label=label)
        ax_t.annotate(f"{means[-1]:.2f} s", (ranks[-1], means[-1]), textcoords="offset points",
                      xytext=(0, label_dy), ha="center", color=INK)
        ax_s.plot(ranks, speedup, fmt, color=color, lw=2, ms=7, label=label)
        ax_e.plot(ranks, efficiency, fmt, color=color, lw=2, ms=7, label=label)

    if not all_ranks:
        plt.close(fig)
        return
    ranks = np.array(sorted(all_ranks))

    rank_axis(ax_t, ranks)
    log_seconds_axis(ax_t)
    ax_t.set(ylabel="execution time [s]", title=f"{cfg['name']} runtime, N={n}, T={t}")

    ax_s.plot(ranks, ranks, color=MUTED, lw=1.5, ls=":", label="ideal")
    rank_axis(ax_s, ranks)
    ax_s.set_yscale("log")
    ax_s.set_yticks(ranks, ranks)
    ax_s.yaxis.set_minor_locator(NullLocator())
    ax_s.set(ylabel="speedup vs. own 1-rank run", title="Strong scaling")

    ax_e.axhline(1, color=MUTED, lw=1.5, ls=":")
    rank_axis(ax_e, ranks)
    ax_e.set(ylabel="parallel efficiency (speedup / ranks)", title="Parallel efficiency",
             ylim=(0, 1.15))

    for ax in (ax_t, ax_s, ax_e):
        ax.grid(True, which="major", alpha=0.6)
        ax.legend(frameon=False)

    fig.tight_layout()
    fig.savefig(out_png, dpi=150)
    plt.close(fig)
    print(f"saved {out_png}")


def ratio(data, cfg, out_png):
    uni, cor = cfg["mpi"], cfg["imbalance"]
    workloads = sorted({(b, s) for (p, _, b, s) in data if p == cor})
    ranks = sorted({r for (p, r, _, _) in data if p == cor})
    if not workloads:
        print(f"no {cor} results found", file=sys.stderr)
        return

    values = np.full((len(workloads), len(ranks)), np.nan)
    for i, (b, s) in enumerate(workloads):
        for j, r in enumerate(ranks):
            if (uni, r, b, s) in data and (cor, r, b, s) in data:
                values[i, j] = np.mean(data[(cor, r, b, s)]) / np.mean(data[(uni, r, b, s)])

    # reversed colormap: orange = corner slower, blue = corner faster
    ratio_heatmap(values, workloads, ranks,
                  title=f"{cfg['name']}: runtime corner / uniform (>1 = corner slower)",
                  cbar_label="runtime ratio (log scale)",
                  out_png=out_png, cmap=DIVERGING.reversed())


def main():
    args = common_args("uniform vs. load-imbalance comparison").parse_args()
    data = load_all(args.csv)
    algo = args.algo or detect_algo(data, key="imbalance")
    cfg = ALGOS[algo]
    scaling(data, cfg, args.N, args.T, out_path(args, f"{algo}_load_imbalance_scaling.png"))
    ratio(data, cfg, out_path(args, f"{algo}_load_imbalance_ratio.png"))


if __name__ == "__main__":
    main()
