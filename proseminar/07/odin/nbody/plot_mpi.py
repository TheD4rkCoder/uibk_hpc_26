"""Plots for the MPI n-body versions (naive and Barnes-Hut).

Reads the CSV produced by parse_results.py (for MPI programs the "threads"
column holds the number of ranks) and writes, next to the CSV:

  <algo>_speedup_heatmap.png  speedup of the MPI version over its sequential
                              version for every workload (N, T) x rank count
  <algo>_runtime.png          runtime vs. ranks for one workload, sequential
                              version as baseline
  <algo>_strong_scaling.png   speedup and parallel efficiency vs. ranks for the
                              same workload

<algo> is "naive" (nbody / nbody_mpi) or "bh" (barnes-hut / barnes-hut_mpi).

Usage: python3 plot_mpi.py [results.csv] [--algo naive|bh] [-N 5000] [-T 100] [--out-dir DIR]
       --algo is detected from the CSV if omitted
"""

import argparse
import csv
import os
import sys
from collections import defaultdict

import matplotlib.pyplot as plt
import numpy as np
from matplotlib.colors import LinearSegmentedColormap, TwoSlopeNorm
from matplotlib.ticker import FuncFormatter, LogLocator, NullFormatter, NullLocator

# program names as they appear in the CSV
ALGOS = {
    "naive": dict(seq="nbody", mpi="nbody_mpi", imbalance="nbody_mpi_load_imbalance",
                  name="naive"),
    "bh": dict(seq="barnes-hut", mpi="barnes-hut_mpi",
               imbalance="barnes-hut_mpi_load_imbalance", name="Barnes-Hut"),
}

# colors
BLUE = "#2a78d6"
ORANGE = "#eb6834"
INK = "#0b0b0b"
INK_2 = "#52514e"
MUTED = "#898781"
SURFACE = "#fcfcfb"
# diverging: orange = slower than sequential, gray = equal, blue = faster
DIVERGING = LinearSegmentedColormap.from_list(
    "slow_fast", ["#b5441b", ORANGE, "#f0efec", "#5598e7", "#104281"])

plt.rcParams.update({
    "figure.facecolor": SURFACE,
    "axes.facecolor": SURFACE,
    "axes.edgecolor": MUTED,
    "axes.labelcolor": INK_2,
    "axes.titlecolor": INK,
    "xtick.color": INK_2,
    "ytick.color": INK_2,
    "grid.color": "#e4e3df",
    "axes.spines.top": False,
    "axes.spines.right": False,
})


# ---------- shared helpers (also used by plot_load_imbalance.py) ----------

def load(csv_path):
    """Return {(program, procs, bodies, steps): [times]}"""
    data = defaultdict(list)
    with open(csv_path) as f:
        for r in csv.DictReader(f):
            key = (r["program"], int(r["threads"]), int(r["bodies"]), int(r["steps"]))
            data[key].append(float(r["time"]))
    return data


def load_all(paths):
    data = defaultdict(list)
    for p in paths:
        for key, times in load(p).items():
            data[key].extend(times)
    return data


def detect_algo(data, key="mpi"):
    """Pick the algorithm whose <key> program occurs in the data."""
    programs = {p for (p, _, _, _) in data}
    found = [a for a, cfg in ALGOS.items() if cfg[key] in programs]
    if len(found) != 1:
        sys.exit(f"cannot detect algorithm (found {found or 'none'}), pass --algo naive|bh")
    return found[0]


def common_args(description):
    ap = argparse.ArgumentParser(description=description)
    ap.add_argument("csv", nargs="*", default=["results.csv"],
                    help="CSV file(s) from parse_results.py (merged)")
    ap.add_argument("--algo", choices=ALGOS, help="naive or bh (default: detect)")
    ap.add_argument("-N", type=int, default=5000, help="bodies for the line plots")
    ap.add_argument("-T", type=int, default=100, help="steps for the line plots")
    ap.add_argument("--out-dir", help="output directory (default: next to the first CSV)")
    return ap


def out_path(args, name):
    d = args.out_dir or os.path.dirname(os.path.abspath(args.csv[0]))
    return os.path.join(d, name)


def rank_axis(ax, ranks):
    ax.set_xscale("log")
    ax.set_xticks(ranks, ranks)
    ax.xaxis.set_minor_locator(NullLocator())
    ax.set_xlabel("MPI ranks")


def log_seconds_axis(ax):
    """log y axis labelled at 1, 2, 5 x 10^k with plain numbers"""
    ax.set_yscale("log")
    ax.yaxis.set_major_locator(LogLocator(base=10, subs=(1.0, 2.0, 5.0)))
    ax.yaxis.set_major_formatter(FuncFormatter(lambda v, _: f"{v:g}"))
    ax.yaxis.set_minor_locator(LogLocator(base=10, subs=np.arange(1, 10)))
    ax.yaxis.set_minor_formatter(NullFormatter())
    ax.grid(True, which="minor", axis="y", alpha=0.25)


def ratio_heatmap(values, workloads, ranks, title, cbar_label, out_png, cmap=DIVERGING):
    """Heatmap of ratios on a log2 scale centred at 1; NaN cells shown as '–'."""
    log_v = np.log2(values)
    lim = max(1.0, np.nanmax(np.abs(log_v))) if np.isfinite(log_v).any() else 1.0
    norm = TwoSlopeNorm(vmin=-lim, vcenter=0, vmax=lim)

    fig, ax = plt.subplots(figsize=(1.0 * len(ranks) + 3, 0.42 * len(workloads) + 1.8))
    im = ax.imshow(np.ma.masked_invalid(log_v), cmap=cmap, norm=norm, aspect="auto")

    for i in range(len(workloads)):
        for j in range(len(ranks)):
            v = values[i, j]
            if np.isnan(v):
                ax.text(j, i, "–", ha="center", va="center", color=MUTED, fontsize=8)
                continue
            dark_cell = abs(log_v[i, j]) > 0.6 * lim
            ax.text(j, i, f"{v:.2g}", ha="center", va="center", fontsize=8,
                    color="#ffffff" if dark_cell else INK)

    ax.set_xticks(range(len(ranks)), ranks)
    ax.set_yticks(range(len(workloads)), [f"N={b}, T={s}" for b, s in workloads])
    ax.set_xlabel("MPI ranks")
    ax.set_title(title)
    for side in ("left", "bottom"):
        ax.spines[side].set_visible(False)
    ax.tick_params(length=0)
    # thin surface-coloured gaps between cells
    ax.set_xticks(np.arange(-0.5, len(ranks)), minor=True)
    ax.set_yticks(np.arange(-0.5, len(workloads)), minor=True)
    ax.grid(which="minor", color=SURFACE, linewidth=2)
    ax.tick_params(which="minor", length=0)

    ticks = np.arange(-np.floor(lim), np.floor(lim) + 1)
    cbar = fig.colorbar(im, ax=ax, ticks=ticks, shrink=0.8)
    cbar.ax.set_yticklabels([f"{2 ** t:g}×" for t in ticks])
    cbar.set_label(cbar_label)
    cbar.outline.set_visible(False)

    fig.tight_layout()
    fig.savefig(out_png, dpi=150)
    plt.close(fig)
    print(f"saved {out_png}")


# ---------- plots ----------

def heatmap(data, cfg, out_png):
    seq, mpi = cfg["seq"], cfg["mpi"]
    workloads = sorted({(b, s) for (p, _, b, s) in data if p == mpi})
    ranks = sorted({r for (p, r, _, _) in data if p == mpi})
    if not workloads:
        print(f"no {mpi} results found", file=sys.stderr)
        return

    speedup = np.full((len(workloads), len(ranks)), np.nan)
    for i, (b, s) in enumerate(workloads):
        if (seq, 1, b, s) not in data:
            continue
        t_seq = np.mean(data[(seq, 1, b, s)])
        for j, r in enumerate(ranks):
            if (mpi, r, b, s) in data:
                speedup[i, j] = t_seq / np.mean(data[(mpi, r, b, s)])

    ratio_heatmap(speedup, workloads, ranks,
                  title=f"Speedup of {mpi} over sequential {seq}",
                  cbar_label="speedup (log scale, <1 = slower than sequential)",
                  out_png=out_png)


def workload_series(data, prog, n, t):
    ranks = sorted(r for (p, r, b, s) in data if p == prog and b == n and s == t)
    means = np.array([np.mean(data[(prog, r, n, t)]) for r in ranks])
    stds = np.array([np.std(data[(prog, r, n, t)]) for r in ranks])
    return np.array(ranks), means, stds


def runtime(data, cfg, n, t, out_png):
    seq, mpi = cfg["seq"], cfg["mpi"]
    ranks, means, stds = workload_series(data, mpi, n, t)
    if len(ranks) == 0:
        print(f"no {mpi} results for N={n}, T={t}", file=sys.stderr)
        return
    seq_times = data.get((seq, 1, n, t))

    fig, ax = plt.subplots(figsize=(7, 4.5))
    ax.errorbar(ranks, means, yerr=stds, fmt="o-", color=BLUE, lw=2, ms=7,
                capsize=3, label=mpi)
    if seq_times:
        ax.axhline(np.mean(seq_times), color=INK_2, lw=1.5, ls="--",
                   label=f"sequential {seq} ({np.mean(seq_times):.2f} s)")
    ax.annotate(f"{means[-1]:.2f} s", (ranks[-1], means[-1]),
                textcoords="offset points", xytext=(0, 10), ha="center", color=INK)
    rank_axis(ax, ranks)
    log_seconds_axis(ax)
    ax.set(ylabel="execution time [s]", title=f"{cfg['name']} runtime, N={n}, T={t}")
    ax.grid(True, which="major", alpha=0.6)
    ax.legend(frameon=False)

    fig.tight_layout()
    fig.savefig(out_png, dpi=150)
    plt.close(fig)
    print(f"saved {out_png}")


def strong_scaling(data, cfg, n, t, out_png):
    seq, mpi = cfg["seq"], cfg["mpi"]
    ranks, means, _ = workload_series(data, mpi, n, t)
    if len(ranks) == 0:
        return
    seq_times = data.get((seq, 1, n, t))
    if seq_times:
        base, base_label = np.mean(seq_times), f"sequential {seq}"
    else:
        base, base_label = means[0] * ranks[0], f"{mpi} with {ranks[0]} rank"
        print(f"no sequential result for N={n}, T={t}, using {base_label}", file=sys.stderr)
    speedup = base / means
    efficiency = speedup / ranks

    fig, (ax_s, ax_e) = plt.subplots(1, 2, figsize=(12, 4.5))

    ax_s.plot(ranks, ranks, color=MUTED, lw=1.5, ls=":", label="ideal")
    ax_s.plot(ranks, speedup, "o-", color=BLUE, lw=2, ms=7, label=mpi)
    ax_s.annotate(f"{speedup[-1]:.1f}×", (ranks[-1], speedup[-1]),
                  textcoords="offset points", xytext=(-8, 8), ha="right", color=INK)
    rank_axis(ax_s, ranks)
    ax_s.set_yscale("log")
    ax_s.set_yticks(ranks, ranks)
    ax_s.yaxis.set_minor_locator(NullLocator())
    ax_s.set(ylabel=f"speedup vs. {base_label}",
             title=f"{cfg['name']} strong scaling, N={n}, T={t}")
    ax_s.grid(True, alpha=0.6)
    ax_s.legend(frameon=False)

    ax_e.axhline(1, color=MUTED, lw=1.5, ls=":")
    ax_e.plot(ranks, efficiency, "o-", color=BLUE, lw=2, ms=7)
    rank_axis(ax_e, ranks)
    ax_e.set(ylabel="parallel efficiency (speedup / ranks)", title="Parallel efficiency",
             ylim=(0, max(1.1, efficiency.max() * 1.1)))
    ax_e.grid(True, alpha=0.6)

    fig.tight_layout()
    fig.savefig(out_png, dpi=150)
    plt.close(fig)
    print(f"saved {out_png}")


def main():
    args = common_args("MPI runtime / scaling plots").parse_args()
    data = load_all(args.csv)
    algo = args.algo or detect_algo(data)
    cfg = ALGOS[algo]
    heatmap(data, cfg, out_path(args, f"{algo}_speedup_heatmap.png"))
    runtime(data, cfg, args.N, args.T, out_path(args, f"{algo}_runtime.png"))
    strong_scaling(data, cfg, args.N, args.T, out_path(args, f"{algo}_strong_scaling.png"))


if __name__ == "__main__":
    main()
