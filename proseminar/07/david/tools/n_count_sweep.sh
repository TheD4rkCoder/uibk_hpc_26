#!/bin/bash
# Record interactions/particle for the theta=1 tree as a function of N.
# Sequential, 100 steps, so the per-particle count is averaged over the run.
#
#   ./tools/n_count_sweep.sh

set -euo pipefail

cd "$(dirname "$0")/.."

OUT=results/interactions_n.csv
mkdir -p results bin
echo "n,inter_total,inter_pp" > "$OUT"

for N in 1000 2000 5000 10000 20000; do
	BIN="bin/cnt_n${N}"
	rm -f "$BIN"
	make -s BIN="$BIN" N="$N" STEPS=100 \
		EXTRA="-DOPENING_CRITERION -DTHETA=1.0 -DCOUNT_INTERACTIONS"
	line=$("$BIN")
	printf '%s\n' "$line" >&2
	total=$(grep -o 'inter_total=[^ ]*' <<< "$line" | cut -d= -f2)
	pp=$(grep -o 'inter_pp=[^ ]*' <<< "$line" | cut -d= -f2)
	printf '%s,%s,%s\n' "$N" "$total" "$pp" >> "$OUT"
done

echo "wrote $OUT"
