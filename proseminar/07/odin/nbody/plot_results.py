"""Compare naive nbody vs. Barnes-Hut across problem sizes.

Reads the CSV produced by parse_results.py and writes nbody_vs_barnes_hut.png:
  left:  mean execution time vs. number of bodies (log-log), one line
         per program and time-step count, error bars = std over repetitions
  right: speedup (naive / Barnes-Hut) vs. number of bodies
"""

import csv
import sys
from collections import defaultdict

import matplotlib.pyplot as plt
import numpy as np

PROGRAMS = {"nbody": "naive", "barnes-hut": "Barnes-Hut"}
STYLE = {"nbody": "o--", "barnes-hut": "s-"}


def load(csv_path):
    """Return {(program, steps, bodies): [times]}"""
    data = defaultdict(list)
    with open(csv_path) as f:
        for r in csv.DictReader(f):
            data[(r["program"], int(r["steps"]), int(r["bodies"]))].append(float(r["time"]))
    return data


def main(csv_path="results.csv", out_png="nbody_vs_barnes_hut.png"):
    data = load(csv_path)
    steps_list = sorted({s for (_, s, _) in data})
    colors = dict(zip(steps_list, plt.cm.viridis(np.linspace(0, 0.85, len(steps_list)))))

    fig, (ax_t, ax_s) = plt.subplots(1, 2, figsize=(13, 5))

    for steps in steps_list:
        for prog, label in PROGRAMS.items():
            bodies = sorted(b for (p, s, b) in data if p == prog and s == steps)
            if not bodies:
                continue
            means = [np.mean(data[(prog, steps, b)]) for b in bodies]
            stds = [np.std(data[(prog, steps, b)]) for b in bodies]
            ax_t.errorbar(bodies, means, yerr=stds, fmt=STYLE[prog], color=colors[steps],
                          capsize=3, label=f"{label}, T={steps}")

        # speedup only where both programs have results
        common = sorted(b for (p, s, b) in data
                        if p == "nbody" and s == steps and ("barnes-hut", steps, b) in data)
        if common:
            speedup = [np.mean(data[("nbody", steps, b)]) / np.mean(data[("barnes-hut", steps, b)])
                       for b in common]
            ax_s.plot(common, speedup, "o-", color=colors[steps], label=f"T={steps}")

    ax_t.set(xscale="log", yscale="log", xlabel="number of bodies N",
             ylabel="execution time [s]", title="Execution time")
    ax_t.grid(True, which="both", alpha=0.3)
    ax_t.legend(fontsize=8, ncol=2)

    ax_s.axhline(1, color="gray", lw=1, ls=":")
    ax_s.set(xscale="log", xlabel="number of bodies N",
             ylabel="speedup (naive / Barnes-Hut)", title="Barnes-Hut speedup over naive")
    ax_s.grid(True, which="both", alpha=0.3)
    ax_s.legend(fontsize=8)

    fig.tight_layout()
    fig.savefig(out_png, dpi=150)
    print(f"saved {out_png}")


if __name__ == "__main__":
    main(*sys.argv[1:3])
