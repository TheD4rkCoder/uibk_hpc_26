#!/usr/bin/env python3
"""Make the report figures from results/summary.csv and results/accuracy.csv.

Run after tools/merge_results.py.  Missing inputs simply skip the corresponding
figure, so this is safe to run while the benchmark matrix is still filling in.
"""

import csv
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.environ.setdefault("MPLCONFIGDIR", os.path.join(ROOT, "results", ".mplcache"))

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

SUMMARY = os.path.join(ROOT, "results", "summary.csv")
ACCURACY = os.path.join(ROOT, "results", "accuracy.csv")
FIGDIR = os.path.join(ROOT, "results", "figs")

RANK_SERIES = [
    ("bh_t1_r", "BH, theta=1", "C0"),
    ("bh_off_r", "BH, no criterion", "C1"),
    ("direct_r", "Direct", "C2"),
    ("direct_sym_r", "Direct, symmetric", "C3"),
]

BALANCE_CONFIGS = [
    ("uniform", "slab", "uniform, spatial", "C0", "-"),
    ("uniform", "slab_balanced", "uniform, balanced", "C0", "--"),
    ("corner", "slab", "corner, spatial", "C1", "-"),
    ("corner", "slab_balanced", "corner, balanced", "C1", "--"),
    ("uniform", "index", "uniform, index", "C2", ":"),
    ("corner", "index", "corner, index", "C3", ":"),
    ("uniform", "tree", "uniform, tree", "C4", "-."),
    ("corner", "tree", "corner, tree", "C5", "-."),
    ("uniform", "treecost", "uniform, tree cost", "C6", "-."),
    ("corner", "treecost", "corner, tree cost", "C7", "-."),
]


def numeric(value):
    try:
        return float(value)
    except (TypeError, ValueError):
        return None


def load_summary():
    if not os.path.exists(SUMMARY):
        return []
    rows = []
    with open(SUMMARY) as handle:
        for row in csv.DictReader(handle):
            for key in ("total", "build", "force", "comm", "force_max",
                        "force_avg", "force_min", "inter_total", "inter_max",
                        "inter_pp", "total_min", "total_max", "total_spread"):
                row[key] = numeric(row.get(key))
            for key in ("ranks", "n", "steps", "n_reps"):
                row[key] = int(row[key]) if row.get(key) not in (None, "") else None
            rows.append(row)
    return rows


def series(rows, prefix):
    selected = [r for r in rows if r["tag"].startswith(prefix)
                and r["n"] == 5000 and r["steps"] == 100]
    return sorted(selected, key=lambda r: r["ranks"])


def save(fig, name):
    os.makedirs(FIGDIR, exist_ok=True)
    path = os.path.join(FIGDIR, name)
    fig.tight_layout()
    fig.savefig(path, dpi=160)
    plt.close(fig)
    print(f"wrote {path}")


def log_rank_axis(ax, ranks):
    ax.set_xscale("log", base=2)
    ax.set_xticks(ranks)
    ax.set_xticklabels([str(r) for r in ranks])
    ax.minorticks_off()


def fig_time(rows):
    fig, ax = plt.subplots(figsize=(6.4, 4.2))
    for prefix, label, color in RANK_SERIES:
        pts = series(rows, prefix)
        if not pts:
            continue
        ax.plot([p["ranks"] for p in pts], [p["total"] for p in pts],
                "o-", color=color, label=label)
    if not ax.lines:
        plt.close(fig)
        return
    all_ranks = sorted({p["ranks"] for prefix, _, _ in RANK_SERIES
                        for p in series(rows, prefix)})
    if all_ranks:
        log_rank_axis(ax, all_ranks)
    ax.set_yscale("log")
    ax.set_xlabel("MPI ranks")
    ax.set_ylabel("wall time [s]")
    ax.set_title("Wall time, N=5000, 100 steps")
    ax.grid(True, which="both", alpha=0.25)
    ax.legend()
    save(fig, "fig_time.png")


def fig_speedup(rows, efficiency=False):
    fig, ax = plt.subplots(figsize=(6.4, 4.2))
    any_line = False
    for prefix, label, color in RANK_SERIES:
        pts = series(rows, prefix)
        if not pts:
            continue
        base = next((p for p in pts if p["ranks"] == 1), None)
        if base is None:
            continue
        ranks = [p["ranks"] for p in pts]
        speed = [base["total"] / p["total"] for p in pts]
        values = [s / r for s, r in zip(speed, ranks)] if efficiency else speed
        ax.plot(ranks, values, "o-", color=color, label=label)
        any_line = True
    if not any_line:
        plt.close(fig)
        return
    if efficiency:
        ax.axhline(1.0, color="k", ls="--", lw=1, label="ideal")
        ax.set_ylim(0, 1.1)
        ax.set_ylabel("parallel efficiency")
        ax.set_title("Parallel efficiency, N=5000, 100 steps")
    else:
        ranks = [p["ranks"] for prefix, _, _ in RANK_SERIES for p in series(rows, prefix)]
        if ranks:
            ax.plot([min(ranks), max(ranks)], [min(ranks), max(ranks)],
                    "k--", lw=1, label="ideal")
        ax.set_ylabel("speedup vs 1 rank")
        ax.set_title("Speedup, N=5000, 100 steps")
        ax.set_yscale("log")
    all_ranks = sorted({p["ranks"] for prefix, _, _ in RANK_SERIES
                        for p in series(rows, prefix)})
    if all_ranks:
        log_rank_axis(ax, all_ranks)
    ax.set_xlabel("MPI ranks")
    ax.grid(True, which="both", alpha=0.25)
    ax.legend()
    save(fig, "fig_efficiency.png" if efficiency else "fig_speedup.png")


def fig_breakdown(rows):
    pts = series(rows, "bh_t1_r")
    if not pts:
        return
    ranks = [p["ranks"] for p in pts]
    fig, ax = plt.subplots(figsize=(6.4, 4.2))
    for key, label, color in [("force", "force", "C0"),
                              ("build", "tree build", "C1"),
                              ("comm", "allgather", "C2"),
                              ("total", "total", "k")]:
        values = [p[key] for p in pts]
        if any(v is None for v in values):
            continue
        ax.plot(ranks, values, "o-" if key != "total" else "s--",
                color=color, label=label)
    log_rank_axis(ax, ranks)
    ax.set_yscale("log")
    ax.set_xlabel("MPI ranks")
    ax.set_ylabel("time [s]")
    ax.set_title("Time breakdown, BH theta=1, N=5000")
    ax.grid(True, which="both", alpha=0.25)
    ax.legend()
    save(fig, "fig_breakdown.png")


def fig_theta_time(rows):
    by_tag = {r["tag"]: r for r in rows}
    points = [(0.25, "seq_t025_r1"), (0.5, "seq_t05_r1"), (1.0, "seq_t1_r1"),
              (2.0, "seq_t2_r1"), (4.0, "seq_t4_r1")]
    points = [(theta, by_tag[tag]) for theta, tag in points
              if tag in by_tag and by_tag[tag]["total"]]
    if not points:
        return
    fig, ax = plt.subplots(figsize=(6.4, 4.2))
    ax.plot([p[0] for p in points], [p[1]["total"] for p in points],
            "o-", color="C0", label="BH, opening angle")
    if "seq_off_r1" in by_tag and by_tag["seq_off_r1"]["total"]:
        ax.axhline(by_tag["seq_off_r1"]["total"], color="C1", ls="--",
                   label="BH, no criterion")
    if "seq_topdown_r1" in by_tag and by_tag["seq_topdown_r1"]["total"]:
        ax.axhline(by_tag["seq_topdown_r1"]["total"], color="C2", ls=":",
                   label="top-down")
    ax.set_xscale("log")
    ax.set_yscale("log")
    ax.set_xlabel("opening angle theta")
    ax.set_ylabel("sequential wall time [s]")
    ax.set_title("Opening-angle cost, N=5000, 100 steps")
    ax.grid(True, which="both", alpha=0.25)
    ax.legend()
    save(fig, "fig_theta_time.png")


def fig_n_scaling(rows):
    by_rank = {1: {}, 12: {}, 96: {}}
    for row in rows:
        if row["variant"] != "bh" or row["steps"] != 100:
            continue
        if row["split"] != "index" or row["dist"] != "uniform" or row["vel"] != "normal":
            continue
        if row["tag"].startswith("bh_t1_r") and row["n"] == 5000:
            n = 5000
        elif row["tag"].startswith("bh_t1_n"):
            n = row["n"]
        else:
            continue
        if row["ranks"] in by_rank:
            by_rank[row["ranks"]][n] = row["total"]
    if not any(by_rank.values()):
        return
    fig, ax = plt.subplots(figsize=(6.4, 4.2))
    for rank, color in [(1, "C0"), (12, "C1"), (96, "C2")]:
        points = sorted(by_rank[rank].items())
        if not points:
            continue
        ax.plot([p[0] for p in points], [p[1] for p in points],
                "o-", color=color, label=f"{rank} rank(s)")
    ax.set_xscale("log")
    ax.set_yscale("log")
    ax.set_xlabel("N particles")
    ax.set_ylabel("wall time [s]")
    ax.set_title("Problem-size scaling, BH theta=1")
    ax.grid(True, which="both", alpha=0.25)
    ax.legend()
    save(fig, "fig_n_scaling.png")


def fig_balance_speedup(rows):
    fig, axes = plt.subplots(1, 2, figsize=(10.5, 4.2), sharey=True)
    any_line = False
    for ax, dist in zip(axes, ("uniform", "corner")):
        for cfg_dist, split, label, color, style in BALANCE_CONFIGS:
            if cfg_dist != dist:
                continue
            prefix = f"bal_{dist}_{split}_r"
            pts = sorted([r for r in rows if r["tag"].startswith(prefix)],
                         key=lambda r: r["ranks"])
            if not pts:
                continue
            base = next((p for p in pts if p["ranks"] == 1), None)
            if base is None:
                continue
            ranks = [p["ranks"] for p in pts]
            speed = [base["total"] / p["total"] for p in pts]
            ax.plot(ranks, speed, "o" + style, color=color, label=label)
            any_line = True
        ax.plot([1, 96], [1, 96], "k--", lw=1, label="ideal")
        ax.set_yscale("log")
        all_ranks = sorted({r["ranks"] for cfg_dist, split2, _, _, _ in BALANCE_CONFIGS
                            if cfg_dist == dist
                            for r in rows if r["tag"].startswith(f"bal_{dist}_{split2}_r")})
        if all_ranks:
            log_rank_axis(ax, all_ranks)
        ax.set_xlabel("MPI ranks")
        ax.set_title(f"{dist} distribution")
        ax.grid(True, which="both", alpha=0.25)
        ax.legend(fontsize=8)
    if not any_line:
        plt.close(fig)
        return
    axes[0].set_ylabel("speedup vs 1 rank")
    fig.suptitle("Load balance, BH theta=1, N=5000, 100 steps")
    save(fig, "fig_balance_speedup.png")


IMBALANCE_CONFIGS = [
    ("slab_balanced", "balanced", "C1", "--"),
    ("index", "index", "C2", ":"),
    ("tree", "tree", "C4", "-."),
    ("adaptive", "tree interactions", "C5", (0, (3, 1, 1, 1))),
    ("visited", "tree visited", "C6", (0, (5, 1, 1, 1, 1, 1))),
]


def _imbalance_points(rows, dist, split, metric, base="bal"):
    if metric == "force":
        prefix = f"{base}_{dist}_{split}_r"
        candidates = [r for r in rows if r["tag"].startswith(prefix)
                      and r["force_avg"] and r["force_max"]]
        return sorted([(r["ranks"], r["force_max"] / r["force_avg"])
                       for r in candidates if r["ranks"]])
    prefixes = [f"cnt_{base}_{dist}_{split}_r", f"{base}_{dist}_{split}_r"]
    candidates = []
    for prefix in prefixes:
        candidates = [r for r in rows if r["tag"].startswith(prefix)
                      and r["inter_total"] and r["inter_max"]]
        if candidates:
            break
    return sorted([(r["ranks"], r["inter_max"] / (r["inter_total"] / r["ranks"]))
                   for r in candidates if r["ranks"]])


def fig_balance_imbalance(rows):
    fig, axes = plt.subplots(2, 2, figsize=(12.0, 7.0), sharex=True)
    metrics = (("force", "per-rank force time / average",
                "force-loop imbalance"),
               ("inter", "per-rank interactions / average",
                "interaction-count imbalance"))
    any_line = False
    for row_idx, (metric, ylabel, row_title) in enumerate(metrics):
        for col_idx, dist in enumerate(("uniform", "corner")):
            ax = axes[row_idx][col_idx]
            for split, label, color, style in IMBALANCE_CONFIGS:
                pts = _imbalance_points(rows, dist, split, metric)
                if not pts:
                    continue
                ax.plot([p[0] for p in pts], [p[1] for p in pts],
                        "o", linestyle=style, color=color, label=label, ms=4)
                any_line = True
            ax.axhline(1.0, color="k", lw=0.8, ls="--")
            ax.set_xscale("log", base=2)
            ax.set_ylim(1.0, 2.2)
            ranks = sorted({r["ranks"] for r in rows
                            if r["tag"].startswith(f"bal_{dist}_") and r["ranks"]})
            if ranks:
                log_rank_axis(ax, ranks)
            ax.set_xlabel("MPI ranks")
            ax.set_ylabel(ylabel)
            ax.set_title(f"{row_title}, {dist}")
            ax.grid(True, alpha=0.25)
            ax.legend(fontsize=7, ncol=2)
    if not any_line:
        plt.close(fig)
        return
    fig.suptitle("Near-balanced splits: load imbalance, BH theta=1, N=5000, 100 steps")
    save(fig, "fig_balance_imbalance.png")


def fig_balance_spatial(rows):
    fig, axes = plt.subplots(1, 2, figsize=(10.5, 4.2), sharey=True)
    metrics = (("force", "per-rank force time / average",
                "force-loop imbalance"),
               ("inter", "per-rank interactions / average",
                "interaction-count imbalance"))
    any_line = False
    for ax, (metric, ylabel, title) in zip(axes, metrics):
        for dist, color in (("uniform", "C0"), ("corner", "C1")):
            pts = _imbalance_points(rows, dist, "slab", metric)
            if not pts:
                continue
            ax.plot([p[0] for p in pts], [p[1] for p in pts], "o-",
                    color=color, label=f"{dist} distribution")
            any_line = True
        ax.axhline(1.0, color="k", lw=0.8, ls="--")
        ax.set_xscale("log", base=2)
        ax.set_ylim(1.0, 12.0)
        ranks = sorted({r["ranks"] for r in rows
                        if r["tag"].startswith("bal_uniform_") and r["ranks"]})
        if ranks:
            log_rank_axis(ax, ranks)
        ax.set_xlabel("MPI ranks")
        ax.set_ylabel(ylabel)
        ax.set_title(title)
        ax.grid(True, alpha=0.25)
        ax.legend(fontsize=8)
    if not any_line:
        plt.close(fig)
        return
    fig.suptitle("Spatial-slab imbalance, BH theta=1, N=5000, 100 steps")
    save(fig, "fig_balance_spatial.png")


def fig_balance_off(rows):
    configs = [("index", "index", "C2", ":"),
               ("tree", "tree", "C4", "-."),
               ("adaptive", "tree interactions", "C5", (0, (3, 1, 1, 1))),
               ("visited", "tree visited", "C6", (0, (5, 1, 1, 1, 1, 1)))]
    fig, axes = plt.subplots(2, 2, figsize=(12.0, 7.0), sharex=True)
    metrics = (("force", "per-rank force time / average",
                "force-loop imbalance"),
               ("inter", "per-rank interactions / average",
                "interaction-count imbalance"))
    any_line = False
    for row_idx, (metric, ylabel, row_title) in enumerate(metrics):
        for col_idx, dist in enumerate(("uniform", "corner")):
            ax = axes[row_idx][col_idx]
            for split, label, color, style in configs:
                pts = _imbalance_points(rows, dist, split, metric, base="off")
                if not pts:
                    continue
                ax.plot([p[0] for p in pts], [p[1] for p in pts],
                        "o", linestyle=style, color=color, label=label, ms=4)
                any_line = True
            ax.axhline(1.0, color="k", lw=0.8, ls="--")
            ax.set_xscale("log", base=2)
            ax.set_ylim(1.0, 2.2)
            ranks = sorted({r["ranks"] for r in rows
                            if r["tag"].startswith(f"off_{dist}_") and r["ranks"]})
            if ranks:
                log_rank_axis(ax, ranks)
            ax.set_xlabel("MPI ranks")
            ax.set_ylabel(ylabel)
            ax.set_title(f"{row_title}, {dist}")
            ax.grid(True, alpha=0.25)
            ax.legend(fontsize=8)
    if not any_line:
        plt.close(fig)
        return
    fig.suptitle("BH without opening criterion: load imbalance, N=5000, 100 steps")
    save(fig, "fig_balance_off.png")


def fig_interactions_approaches(rows):
    if not os.path.exists(ACCURACY):
        return
    entries = []
    with open(ACCURACY) as handle:
        for row in csv.DictReader(handle):
            pp = numeric(row.get("inter_pp"))
            label = row.get("label", "")
            if not pp:
                continue
            if label in ("BH no criterion", "theta=0.25", "theta=0.5",
                         "theta=1.0", "top-down"):
                entries.append((pp, label))
    if not entries:
        return
    n = 5000
    entries.append((n - 1, "direct"))
    entries.sort()
    fig, ax = plt.subplots(figsize=(6.4, 4.0))
    y = list(range(len(entries)))
    values = [e[0] for e in entries]
    labels = [e[1] for e in entries]
    ax.hlines(y, 1, values, color="C0", alpha=0.35, lw=2)
    ax.plot(values, y, "o", color="C0")
    ax.set_xscale("log")
    ax.set_yticks(y)
    ax.set_yticklabels(labels)
    ax.set_xlabel("interactions per particle (single force evaluation)")
    ax.set_title(f"Work per approach, N={n}")
    ax.grid(True, which="both", alpha=0.25)
    save(fig, "fig_interactions_approaches.png")


def fig_progress(rows):
    by_tag = {r["tag"]: r for r in rows}
    seq = [("seq_off_r1", "BH, no criterion", "C0"), ("seq_t1_r1", "BH, theta=1", "C1"),
           ("seq_topdown_r1", "Top-down", "C2"), ("seq_direct_r1", "Direct", "C3"),
           ("seq_direct_sym_r1", "Direct sym", "C4")]
    seq = [(by_tag[tag], label, color) for tag, label, color in seq
           if tag in by_tag and by_tag[tag]["total"]]
    parallel = [("bh_off_r96", "BH, no criterion", "C0"), ("bh_t1_r96", "BH, theta=1", "C1"),
                ("direct_r96", "Direct", "C3"), ("direct_sym_r96", "Direct, symmetric", "C4")]
    parallel = [(by_tag[tag], label, color) for tag, label, color in parallel
                if tag in by_tag and by_tag[tag]["total"]]
    if not seq and not parallel:
        return
    fig, axes = plt.subplots(1, 2, figsize=(10.5, 4.2))
    for ax, entries, title in [(axes[0], seq, "Sequential checkpoints"),
                               (axes[1], parallel, "96 ranks")]:
        if not entries:
            ax.set_visible(False)
            continue
        labels = [e[1] for e in entries]
        values = [e[0]["total"] for e in entries]
        colors = [e[2] for e in entries]
        bars = ax.bar(range(len(entries)), values, color=colors)
        ax.set_xticks(range(len(entries)))
        ax.set_xticklabels(labels, rotation=20, ha="right")
        ax.set_yscale("log")
        ax.set_ylabel("wall time [s]")
        ax.set_title(title)
        ax.grid(True, axis="y", alpha=0.25)
        for bar, value in zip(bars, values):
            ax.text(bar.get_x() + bar.get_width() / 2, value * 1.05,
                    f"{value:.3f}s", ha="center", va="bottom", fontsize=8)
    fig.suptitle("Algorithm progress, N=5000, 100 steps")
    save(fig, "fig_progress.png")


def fig_accuracy(rows):
    if not os.path.exists(ACCURACY):
        return
    points = []
    with open(ACCURACY) as handle:
        for row in csv.DictReader(handle):
            x = numeric(row.get("l2_rel"))
            y = numeric(row.get("inter_pp"))
            if x and y:
                points.append((x, y, row.get("label", "")))
    if not points:
        return
    fig, ax = plt.subplots(figsize=(6.4, 4.2))
    xs = [p[0] for p in points]
    ys = [p[1] for p in points]
    ax.scatter(xs, ys, c="C0", zorder=3)
    for x, y, label in points:
        if label in ("theta=4.0", "BH no criterion"):
            continue
        if label == "theta=2.0":
            ax.annotate("theta=2 / no criterion", (x, y),
                        textcoords="offset points", xytext=(-8, 4),
                        ha="right", fontsize=8)
        else:
            ax.annotate(label, (x, y), textcoords="offset points",
                        xytext=(5, 4), fontsize=8)
    ax.margins(x=0.18)
    ax.set_xscale("log")
    ax.set_yscale("log")
    ax.set_xlabel("relative L2 force error")
    ax.set_ylabel("interactions per particle")
    ax.set_title("Accuracy / work trade-off (single force evaluation)")
    ax.grid(True, which="both", alpha=0.25)
    save(fig, "fig_accuracy.png")



def fig_interactions_n(rows):
    path = os.path.join(ROOT, "results", "interactions_n.csv")
    if not os.path.exists(path):
        return
    points = []
    with open(path) as handle:
        for row in csv.DictReader(handle):
            n = numeric(row.get("n"))
            pp = numeric(row.get("inter_pp"))
            if n and pp:
                points.append((n, pp))
    if not points:
        return
    fig, ax = plt.subplots(figsize=(6.4, 4.2))
    ax.plot([p[0] for p in points], [p[1] for p in points], "o-", color="C0")
    ax.set_xlabel("N particles")
    ax.set_ylabel("interactions per particle and step")
    ax.set_title("Interactions per particle, BH theta=1 (N sweep, 100 steps)")
    ax.grid(True, which="both", alpha=0.25)
    save(fig, "fig_interactions_n.png")


def main():
    rows = load_summary()
    if not rows:
        sys.exit(f"no summary rows: run tools/merge_results.py first ({SUMMARY})")
    figures = [
        ("time", lambda: fig_time(rows)),
        ("speedup", lambda: fig_speedup(rows, efficiency=False)),
        ("efficiency", lambda: fig_speedup(rows, efficiency=True)),
        ("breakdown", lambda: fig_breakdown(rows)),
        ("theta time", lambda: fig_theta_time(rows)),
        ("N scaling", lambda: fig_n_scaling(rows)),
        ("balance speedup", lambda: fig_balance_speedup(rows)),
        ("balance imbalance", lambda: fig_balance_imbalance(rows)),
        ("balance spatial", lambda: fig_balance_spatial(rows)),
        ("balance off", lambda: fig_balance_off(rows)),
        ("progress", lambda: fig_progress(rows)),
        ("accuracy", lambda: fig_accuracy(rows)),
        ("interactions approaches", lambda: fig_interactions_approaches(rows)),
        ("interactions N", lambda: fig_interactions_n(rows)),
    ]
    for name, fn in figures:
        try:
            fn()
        except Exception as exc:  # keep going while the matrix is incomplete
            print(f"skipped {name}: {exc}", file=sys.stderr)


if __name__ == "__main__":
    main()
