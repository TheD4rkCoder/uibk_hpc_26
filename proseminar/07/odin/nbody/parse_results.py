"""Collect all benchmark result files in results/ into a single CSV.

Result files are written by execution_script.sh and named
    <program>_<threads>_<bodies>_<steps>.txt
and contain one "Execution time(s): <t>" line per repetition.
For nbody_mpi the <threads> field holds the number of MPI ranks.

The CSV has one row per repetition:
    program,threads,bodies,steps,run,time
"""

import csv
import re
import sys
from pathlib import Path

FILENAME_RE = re.compile(r"^(?P<program>.+)_(?P<threads>\d+)_(?P<bodies>\d+)_(?P<steps>\d+)\.txt$")
TIME_RE = re.compile(r"Execution time\(s\):\s*([0-9.eE+-]+)")


def parse_results(results_dir="results", out_csv="results.csv"):
    """Parse every *.txt file in results_dir and write all timings to out_csv.

    Returns the list of rows (dicts) that were written.
    """
    rows = []
    for path in sorted(Path(results_dir).glob("*.txt")):
        m = FILENAME_RE.match(path.name)
        if not m:
            print(f"skipping {path.name}: unexpected file name", file=sys.stderr)
            continue

        times = TIME_RE.findall(path.read_text())
        if not times:
            print(f"skipping {path.name}: no timings found", file=sys.stderr)
            continue

        for run, t in enumerate(times, start=1):
            rows.append({
                "program": m["program"],
                "threads": int(m["threads"]),
                "bodies": int(m["bodies"]),
                "steps": int(m["steps"]),
                "run": run,
                "time": float(t),
            })

    rows.sort(key=lambda r: (r["program"], r["threads"], r["bodies"], r["steps"], r["run"]))

    with open(out_csv, "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=["program", "threads", "bodies", "steps", "run", "time"])
        writer.writeheader()
        writer.writerows(rows)

    return rows


if __name__ == "__main__":
    results_dir = sys.argv[1] if len(sys.argv) > 1 else "results"
    out_csv = sys.argv[2] if len(sys.argv) > 2 else "results.csv"
    rows = parse_results(results_dir, out_csv)
    print(f"wrote {len(rows)} rows to {out_csv}")
