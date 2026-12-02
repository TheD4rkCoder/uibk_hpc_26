#!/usr/bin/env python3
"""Merge BENCH lines from results/raw/*.txt into results/summary.csv.

Each raw file is one job (three repetitions of the same point).  The job id is
stripped from the file name to get the configuration tag; the fastest
repetition is kept, since the other two only exist to expose warm-up noise.
"""

import csv
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RAW = os.path.join(ROOT, "results", "raw")
OUT = os.path.join(ROOT, "results", "summary.csv")

NUMERIC = {
    "n", "steps", "ranks", "total", "build", "force", "comm",
    "force_max", "force_avg", "force_min",
    "inter_total", "inter_max", "inter_pp",
}


def parse_line(line):
    row = {}
    for field in line.split()[1:]:
        key, _, value = field.partition("=")
        if key in NUMERIC:
            row[key] = float(value) if "." in value or "e" in value.lower() else int(value)
        else:
            row[key] = value
    return row


def main():
    groups = {}
    for path in sorted(glob.glob(os.path.join(RAW, "*.txt"))):
        tag = re.sub(r"_\d+\.txt$", "", os.path.basename(path))
        with open(path) as handle:
            for line in handle:
                if line.startswith("BENCH "):
                    groups.setdefault(tag, []).append(parse_line(line))

    if not groups:
        sys.exit(f"no BENCH lines found under {RAW}")

    rows = []
    for tag, runs in sorted(groups.items()):
        best = min(runs, key=lambda r: r["total"])
        totals = [r["total"] for r in runs]
        row = {"tag": tag, **best}
        row["n_reps"] = len(runs)
        row["total_min"] = min(totals)
        row["total_max"] = max(totals)
        row["total_spread"] = max(totals) - min(totals)
        rows.append(row)

    columns = ["tag", "variant", "comm_mode", "split", "dist", "vel", "theta", "n", "steps",
               "ranks", "total", "total_min", "total_max", "total_spread",
               "n_reps", "build", "force", "comm",
               "force_max", "force_avg", "force_min",
               "inter_total", "inter_max", "inter_pp"]

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "w", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=columns, extrasaction="ignore")
        writer.writeheader()
        writer.writerows(rows)

    print(f"{len(rows)} configurations -> {OUT}")
    for row in rows:
        print(f"{row['tag']:24s} ranks={row['ranks']:>3} total={row['total']:.6f} "
              f"reps={row['n_reps']} spread={row['total_spread']:.6f}")


if __name__ == "__main__":
    main()
