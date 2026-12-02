#!/bin/bash
# Build the sequential VALIDATE binary for each algorithm and record accuracy
# and interaction counts.  This is machine-independent and is meant to be run
# on the laptop, not on the cluster login node.
#
#   ./tools/accuracy_sweep.sh          # N=5000
#   N=2000 ./tools/accuracy_sweep.sh

set -euo pipefail

cd "$(dirname "$0")/.."

N=${N:-5000}
OUT=results/accuracy.csv
mkdir -p results
echo "label,theta,l2_rel,max_rel,inter_total,inter_pp" > "$OUT"

run() {
	local label=$1
	local theta=$2
	shift 2
	make -B -s validate N="$N" EXTRA="$*"
	local line
	line=$(./validate)
	printf '%s\n' "$line" >&2
	local l2 max_rel total pp
	l2=$(grep -o 'l2_rel=[^ ]*' <<< "$line" | cut -d= -f2)
	max_rel=$(grep -o 'max_rel=[^ ]*' <<< "$line" | cut -d= -f2)
	total=$(grep -o 'inter_total=[^ ]*' <<< "$line" | cut -d= -f2)
	pp=$(grep -o 'inter_pp=[^ ]*' <<< "$line" | cut -d= -f2)
	printf '%s,%s,%s,%s,%s,%s\n' "$label" "$theta" "$l2" "$max_rel" "$total" "$pp" >> "$OUT"
}

run "BH no criterion" off -DCOUNT_INTERACTIONS
for theta in 0.25 0.5 1.0 2.0 4.0; do
	run "theta=${theta}" "$theta" -DOPENING_CRITERION -DTHETA="$theta" -DCOUNT_INTERACTIONS
done
run "top-down" off -DTOPDOWN -DCOUNT_INTERACTIONS

echo "wrote $OUT"
