#!/bin/bash
# Build Assignment 7 binaries and submit one SLURM job per (config, rank count).
# Run on the LCC3 login node from proseminar/07/david.
#
#   ./tools/submit_matrix.sh main      # two-sided vs one-sided scaling (N=5000)
#   ./tools/submit_matrix.sh lock      # passive-target lock/unlock scaling (bh_t1)
#   ./tools/submit_matrix.sh nscale    # problem-size scaling (N=1000..20000)
#   ./tools/submit_matrix.sh pp        # dedicated per-particle comm experiment
#   ./tools/submit_matrix.sh all       # main + lock + nscale + pp

set -euo pipefail

cd "$(dirname "$0")/.."

module load openmpi/3.1.6-gcc-12.2.0-d2gmn55

REPS=${REPS:-3}
TIME=${TIME:-00:15:00}
DRY_RUN=${DRY_RUN:-0}

RANKS=(1 2 4 8 12 24 48 96)

build_bin() {
	local bin_tag=$1
	shift
	local extra="$*"
	rm -f "bin/${bin_tag}"
	make -s BIN="bin/${bin_tag}" CXX=mpicxx \
		N="$N" STEPS="$STEPS" EXTRA="$extra"
}

submit() {
	local bin_tag=$1
	local ranks=$2
	local nodes=$(( (ranks + 11) / 12 ))
	local ppr=$(( (ranks + nodes - 1) / nodes ))
	local tag="${bin_tag}_r${ranks}"
	local cmd=(sbatch --partition=lva --time="$TIME" --exclusive
		--job-name="$tag" --nodes="$nodes" --ntasks="$ranks"
		--ntasks-per-node="$ppr"
		--export=ALL,TAG="$tag",BIN="bin/${bin_tag}",REPS="$REPS"
		tools/run_point.sh)
	if [[ "$DRY_RUN" == 1 ]]; then
		printf '%q ' "${cmd[@]}"
		printf '\n'
	else
		"${cmd[@]}"
	fi
}

matrix_main() {
	export N=5000 STEPS=100
	local cfg tag extra r
	for cfg in \
		"ts_bh_t1|-DMPI -DOPENING_CRITERION -DTHETA=1.0" \
		"os_bh_t1|-DMPI -DOPENING_CRITERION -DTHETA=1.0 -DONE_SIDED" \
		"ts_bh_off|-DMPI" \
		"os_bh_off|-DMPI -DONE_SIDED" \
		"ts_direct|-DMPI -DDIRECT" \
		"os_direct|-DMPI -DDIRECT -DONE_SIDED" \
		"ts_direct_sym|-DMPI -DDIRECT_SYMMETRIC" \
		"os_direct_sym|-DMPI -DDIRECT_SYMMETRIC -DONE_SIDED"; do
		IFS='|' read -r tag extra <<< "$cfg"
		build_bin "$tag" $extra
		for r in "${RANKS[@]}"; do submit "$tag" "$r"; done
	done
}

matrix_lock() {
	export N=5000 STEPS=100
	local r
	build_bin "lock_bh_t1" -DMPI -DOPENING_CRITERION -DTHETA=1.0 -DONE_SIDED_LOCK
	for r in "${RANKS[@]}"; do submit "lock_bh_t1" "$r"; done
}

matrix_nscale() {
	export STEPS=100
	local n r
	for n in 1000 2000 10000 20000; do
		export N="$n"
		build_bin "ts_bh_t1_n${n}" -DMPI -DOPENING_CRITERION -DTHETA=1.0
		build_bin "os_bh_t1_n${n}" -DMPI -DOPENING_CRITERION -DTHETA=1.0 -DONE_SIDED
		build_bin "ts_bh_off_n${n}" -DMPI
		build_bin "os_bh_off_n${n}" -DMPI -DONE_SIDED
		for r in 1 12 96; do
			submit "ts_bh_t1_n${n}" "$r"
			submit "os_bh_t1_n${n}" "$r"
			submit "ts_bh_off_n${n}" "$r"
			submit "os_bh_off_n${n}" "$r"
		done
	done
	export N=5000
}

matrix_pp() {
	export N=5000 STEPS=100
	local r
	build_bin "tspp_bh_t1" -DMPI -DOPENING_CRITERION -DTHETA=1.0 -DTWO_SIDED_PP
	build_bin "ospp_bh_t1" -DMPI -DOPENING_CRITERION -DTHETA=1.0 -DONE_SIDED_PP
	for r in "${RANKS[@]}"; do
		submit "tspp_bh_t1" "$r"
		submit "ospp_bh_t1" "$r"
	done
}

case "${1:-help}" in
	main)   matrix_main ;;
	lock)   matrix_lock ;;
	nscale) matrix_nscale ;;
	pp)     matrix_pp ;;
	all)    matrix_main; matrix_lock; matrix_nscale; matrix_pp ;;
	*)      echo "usage: $0 {main|lock|nscale|pp|all}" >&2; exit 1 ;;
esac
