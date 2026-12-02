#!/bin/bash
# Build the benchmark binaries and submit one job per (configuration, rank count).
# Run this on the LCC3 login node from proseminar/06/david.
#
#   ./tools/submit_matrix.sh dev     # cheap MPI smoke test
#   ./tools/submit_matrix.sh main    # scaling + theta + N sweep
#   ./tools/submit_matrix.sh bal     # Exercise 2 load-balance study
#   ./tools/submit_matrix.sh sym     # direct sum with symmetric pair forces
#   ./tools/submit_matrix.sh counts  # interaction counters (rank and balance)
#   ./tools/submit_matrix.sh tree    # tree-order ownership (uniform/corner)
#   ./tools/submit_matrix.sh all
#
# The jobs write results/raw/<tag>_<jobid>.txt; merge them with
# tools/merge_results.py after they finish.

set -euo pipefail

cd "$(dirname "$0")/.."

module load openmpi/3.1.6-gcc-12.2.0-d2gmn55

REPS=${REPS:-3}
TIME=${TIME:-00:45:00}
DRY_RUN=${DRY_RUN:-0}

RANKS=(1 2 4 8 12 24 48 96)
RANKS_BAL=(1 2 4 8 12 24 48 96)

build_bin() {
	local bin_tag=$1
	shift
	local extra="$*"
	local cxx=g++
	if [[ " $extra " == *" -DMPI "* ]]; then
		cxx=mpicxx
	fi
	rm -f "bin/${bin_tag}"
	make -s BIN="bin/${bin_tag}" CXX="$cxx" \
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

matrix_dev() {
	export N=2000 STEPS=10
	local cfg tag extra
	for cfg in "dev_bh_off|-DMPI" \
	           "dev_bh_t1|-DMPI -DOPENING_CRITERION -DTHETA=1.0" \
	           "dev_direct|-DMPI -DDIRECT" \
	           "dev_topdown|-DTOPDOWN"; do
		IFS='|' read -r tag extra <<< "$cfg"
		build_bin "$tag" $extra
		if [[ "$tag" == "dev_topdown" ]]; then
			submit "$tag" 1
		else
			for r in 1 2 4 12; do submit "$tag" "$r"; done
		fi
	done
}

matrix_main() {
	export N=5000 STEPS=100
	local cfg tag extra

	# MPI scaling at the default configuration.
	for cfg in "bh_t1|-DMPI -DOPENING_CRITERION -DTHETA=1.0" \
	           "bh_off|-DMPI" \
	           "direct|-DMPI -DDIRECT"; do
		IFS='|' read -r tag extra <<< "$cfg"
		build_bin "$tag" $extra
		for r in "${RANKS[@]}"; do submit "$tag" "$r"; done
	done

	# Sequential checkpoints: opening-angle trade-off and top-down.
	for cfg in "seq_off|" \
	           "seq_t025|-DOPENING_CRITERION -DTHETA=0.25" \
	           "seq_t05|-DOPENING_CRITERION -DTHETA=0.5" \
	           "seq_t1|-DOPENING_CRITERION -DTHETA=1.0" \
	           "seq_t2|-DOPENING_CRITERION -DTHETA=2.0" \
	           "seq_t4|-DOPENING_CRITERION -DTHETA=4.0" \
	           "seq_topdown|-DTOPDOWN" \
	           "seq_direct|-DDIRECT"; do
		IFS='|' read -r tag extra <<< "$cfg"
		build_bin "$tag" $extra
		submit "$tag" 1
	done

	# Problem-size scaling at fixed machine sizes.
	local n
	for n in 1000 2000 10000 20000; do
		export N="$n"
		build_bin "bh_t1_n${n}" -DMPI -DOPENING_CRITERION -DTHETA=1.0
		for r in 1 12 96; do submit "bh_t1_n${n}" "$r"; done
	done
	export N=5000
}

matrix_bal() {
	export N=5000 STEPS=100
	local dist split tag extra
	for dist in uniform corner; do
		for split in slab slab_balanced index; do
			tag="bal_${dist}_${split}"
			extra="-DMPI -DOPENING_CRITERION -DTHETA=1.0 -DZERO_VELOCITY"
			if [[ "$dist" == corner ]]; then extra+=" -DCORNER"; fi
			if [[ "$split" == slab ]]; then extra+=" -DSPATIAL_SPLIT"; fi
			if [[ "$split" == slab_balanced ]]; then extra+=" -DBALANCED_SPLIT"; fi
			build_bin "$tag" $extra
			for r in "${RANKS_BAL[@]}"; do submit "$tag" "$r"; done
		done
	done
}



matrix_sym() {
	export N=5000 STEPS=100
	local r

	build_bin seq_direct_sym -DDIRECT_SYMMETRIC
	submit seq_direct_sym 1

	build_bin direct_sym -DMPI -DDIRECT_SYMMETRIC
	for r in "${RANKS[@]}"; do submit direct_sym "$r"; done
}

matrix_counts() {
	# Interaction counters only; timings are not used from these jobs.
	export N=5000 STEPS=100 TIME=${TIME_COUNTS:-00:25:00} REPS=1
	local dist split tag extra

	build_bin cnt_bh_t1 -DMPI -DOPENING_CRITERION -DTHETA=1.0 -DCOUNT_INTERACTIONS
	for r in 1 12 96; do submit cnt_bh_t1 "$r"; done

	for dist in uniform corner; do
		for split in slab slab_balanced index; do
			tag="cnt_bal_${dist}_${split}"
			extra="-DMPI -DOPENING_CRITERION -DTHETA=1.0 -DZERO_VELOCITY -DCOUNT_INTERACTIONS"
			if [[ "$dist" == corner ]]; then extra+=" -DCORNER"; fi
			if [[ "$split" == slab ]]; then extra+=" -DSPATIAL_SPLIT"; fi
			if [[ "$split" == slab_balanced ]]; then extra+=" -DBALANCED_SPLIT"; fi
			build_bin "$tag" $extra
			for r in 1 12 48 96; do submit "$tag" "$r"; done
		done
	done
}

matrix_tree() {
	export N=5000 STEPS=100
	local dist tag extra

	for dist in uniform corner; do
		tag="bal_${dist}_tree"
		extra="-DMPI -DOPENING_CRITERION -DTHETA=1.0 -DZERO_VELOCITY -DTREE_BALANCE"
		if [[ "$dist" == corner ]]; then extra+=" -DCORNER"; fi
		build_bin "$tag" $extra
		for r in "${RANKS_BAL[@]}"; do submit "$tag" "$r"; done
	done

	# Interaction counts for the same tree partition at 96 ranks.
	export TIME=${TIME_COUNTS:-00:25:00}
	for dist in uniform corner; do
		tag="cnt_bal_${dist}_tree"
		extra="-DMPI -DOPENING_CRITERION -DTHETA=1.0 -DZERO_VELOCITY -DTREE_BALANCE -DCOUNT_INTERACTIONS"
		if [[ "$dist" == corner ]]; then extra+=" -DCORNER"; fi
		build_bin "$tag" $extra
		submit "$tag" 96
	done
}

matrix_treecost() {
	export N=5000 STEPS=100 TIME=${TIME_TREE:-00:30:00}
	local dist tag extra

	for dist in uniform corner; do
		tag="bal_${dist}_treecost"
		extra="-DMPI -DOPENING_CRITERION -DTHETA=1.0 -DZERO_VELOCITY -DTREE_BALANCE -DTREE_COST"
		if [[ "$dist" == corner ]]; then extra+=" -DCORNER"; fi
		build_bin "$tag" $extra
		for r in 1 12 96; do submit "$tag" "$r"; done
	done

	export TIME=${TIME_COUNTS:-00:25:00}
	for dist in uniform corner; do
		tag="cnt_bal_${dist}_treecost"
		extra="-DMPI -DOPENING_CRITERION -DTHETA=1.0 -DZERO_VELOCITY -DTREE_BALANCE -DTREE_COST -DCOUNT_INTERACTIONS"
		if [[ "$dist" == corner ]]; then extra+=" -DCORNER"; fi
		build_bin "$tag" $extra
		submit "$tag" 96
	done
}

matrix_adaptive() {
	export N=5000 STEPS=100 TIME=${TIME_ADAPTIVE:-00:30:00}
	local dist tag extra

	for dist in uniform corner; do
		tag="bal_${dist}_adaptive"
		extra="-DMPI -DOPENING_CRITERION -DTHETA=1.0 -DZERO_VELOCITY -DTREE_BALANCE -DTREE_COST -DTREE_ADAPTIVE -DCOUNT_INTERACTIONS"
		if [[ "$dist" == corner ]]; then extra+=" -DCORNER"; fi
		build_bin "$tag" $extra
		for r in "${RANKS_BAL[@]}"; do submit "$tag" "$r"; done
	done
}

matrix_visited() {
	export N=5000 STEPS=100 TIME=${TIME_VISITED:-00:30:00}
	local dist tag extra

	for dist in uniform corner; do
		tag="bal_${dist}_visited"
		extra="-DMPI -DOPENING_CRITERION -DTHETA=1.0 -DZERO_VELOCITY -DTREE_BALANCE -DTREE_COST -DTREE_VISITED -DCOUNT_INTERACTIONS"
		if [[ "$dist" == corner ]]; then extra+=" -DCORNER"; fi
		build_bin "$tag" $extra
		for r in "${RANKS_BAL[@]}"; do submit "$tag" "$r"; done
	done
}


matrix_offbalance() {
	# BH without opening criterion: same ownership variants, compare against index.
	export N=5000 STEPS=100 TIME=${TIME_OFFBAL:-00:25:00}
	local dist split tag extra

	for dist in uniform corner; do
		for split in index tree adaptive visited; do
			tag="off_${dist}_${split}"
			extra="-DMPI -DZERO_VELOCITY -DCOUNT_INTERACTIONS"
			if [[ "$dist" == corner ]]; then extra+=" -DCORNER"; fi
			if [[ "$split" == tree ]]; then extra+=" -DTREE_BALANCE"; fi
			if [[ "$split" == adaptive ]]; then extra+=" -DTREE_BALANCE -DTREE_COST -DTREE_ADAPTIVE"; fi
			if [[ "$split" == visited ]]; then extra+=" -DTREE_BALANCE -DTREE_COST -DTREE_VISITED"; fi
			build_bin "$tag" $extra
			for r in 1 12 48 96; do submit "$tag" "$r"; done
		done
	done
}

matrix_costbias() {
	export N=5000 STEPS=100 TIME=${TIME_BIAS:-00:20:00}
	local b dist tag extra

	for b in 0 1 2 4 8 16; do
		for dist in uniform corner; do
			tag="tcb${b}_${dist}"
			extra="-DMPI -DOPENING_CRITERION -DTHETA=1.0 -DZERO_VELOCITY -DTREE_BALANCE -DTREE_COST -DTREE_COST_BIAS=$b"
			if [[ "$dist" == corner ]]; then extra+=" -DCORNER"; fi
			build_bin "$tag" $extra
			submit "$tag" 96
		done
	done
}

matrix_bal_dev() {
	export N=2000 STEPS=10
	local dist split tag extra
	for dist in uniform corner; do
		for split in slab slab_balanced index; do
			tag="dev_bal_${dist}_${split}"
			extra="-DMPI -DOPENING_CRITERION -DTHETA=1.0 -DZERO_VELOCITY"
			if [[ "$dist" == corner ]]; then extra+=" -DCORNER"; fi
			if [[ "$split" == slab ]]; then extra+=" -DSPATIAL_SPLIT"; fi
			if [[ "$split" == slab_balanced ]]; then extra+=" -DBALANCED_SPLIT"; fi
			build_bin "$tag" $extra
			for r in 1 4 12; do submit "$tag" "$r"; done
		done
	done
}

case "${1:-help}" in
	dev)     matrix_dev ;;
	bal-dev) matrix_bal_dev ;;
	main)    matrix_main ;;
	bal)     matrix_bal ;;
	sym)     matrix_sym ;;
	counts)  matrix_counts ;;
	tree)    matrix_tree ;;
	treecost) matrix_treecost ;;
	costbias) matrix_costbias ;;
	adaptive) matrix_adaptive ;;
	offbalance) matrix_offbalance ;;
	visited) matrix_visited ;;
	all)     matrix_main; matrix_bal; matrix_counts; matrix_tree ;;
	*)       echo "usage: $0 {dev|bal-dev|main|bal|sym|counts|tree|treecost|costbias|adaptive|visited|offbalance|all}" >&2; exit 1 ;;
esac
