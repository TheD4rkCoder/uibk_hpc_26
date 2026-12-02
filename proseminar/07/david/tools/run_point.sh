#!/bin/bash
#SBATCH --partition=lva
#SBATCH --time=00:20:00
#SBATCH --exclusive
#SBATCH --output=logs/%x_%j.out
#SBATCH --error=logs/%x_%j.err

set -euo pipefail

module load openmpi/3.1.6-gcc-12.2.0-d2gmn55

: "${TAG:?TAG is required}"
: "${BIN:?BIN is required}"
REPS=${REPS:-3}

ranks=${SLURM_NTASKS}
nodes=${SLURM_NNODES}
ppr=$(( (ranks + nodes - 1) / nodes ))

mkdir -p results/raw logs

run_once() {
	mpiexec -n "$ranks" --map-by "ppr:${ppr}:node" --bind-to core "./${BIN}"
}

# One discarded run so the measured repetitions see a warm node/cache.
run_once >/dev/null 2>&1

for rep in $(seq 1 "$REPS"); do
	line=$(run_once | grep '^BENCH' | tail -n 1) || true
	if [[ -z "$line" ]]; then
		echo "no BENCH line on repetition ${rep}" >&2
		exit 1
	fi
	echo "$line" >> "results/raw/${TAG}_${SLURM_JOB_ID}.txt"
done
