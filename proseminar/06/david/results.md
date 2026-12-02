# Assignment 06 — MPI Barnes–Hut n-body

All timings below are `N=5000`, 100 timesteps, on the LCC3 `lva` partition
(12 physical cores per node, `--exclusive`), minimum of 3 repetitions after one
discarded warm-up.  The same particle initial conditions are used everywhere
unless stated otherwise.

## Code versions

The code has five compile-time checkpoints:

| version | force calculation | MPI |
|---|---|---|
| `direct` | exact O(N²) pair sum | target split |
| `direct_sym` | exact O(N²), each pair updates both particles | pair split + allreduce |
| `bh_off` | tree, accepts all 7 siblings at every level (no opening criterion) | target split |
| `bh` | tree with opening criterion, default θ=1 | target split |
| `topdown` | tree, each node evaluates its 7 siblings once and passes the force down | sequential only |

The MPI version replicates the tree and all particles on every rank, splits only
the *target* particles over the ranks, and performs one `MPI_Allgatherv` of the
full particle state per timestep.  The symmetric direct variant instead splits
the *pairs*: each rank walks `i = rank, rank + size, ...`, updates both `i` and
`j`, and a single `MPI_Allreduce` sums the accelerations, so no allgather is
needed.  Four ownership rules were tested:
contiguous particle indices (`index`), equal-width x slabs over the fixed
`[-30,30]` domain (`slab`), equal-count x slabs (`slab_balanced`, the 1D
analogue of an ORB decomposition), and a greedy tree-order split (`tree`).
A depth-weighted variant of the tree split (`TREE_COST`) was also tried; see
below.

## Sequential checkpoints

| variant | wall time (s) | relative L2 force error | interactions / particle |
|---|---:|---:|---:|
| direct | 45.212 | 0 (reference) | — |
| direct, symmetric | 25.353 | 0 (reference) | — |
| BH, no criterion | 0.4365 | 0.128112 | 30.0 |
| BH, θ=1 | 5.091 | 0.018587 | 102.6 |
| top-down | 0.1642 | 0.200363 | 9.85 |

The error and interaction numbers are from one force evaluation at `t=0`
(computed with `make validate`).  The direct versions are exact; the others are
approximations.  The symmetric direct version computes each pair once instead
of twice and is 1.78× faster sequentially (25.353 s vs 45.212 s).  A checksum of
the final state matched the naive direct version exactly.

![Algorithm progress](results/figs/fig_progress.png)

## Opening angle

| θ | time (s) | relative L2 error | interactions / particle |
|---:|---:|---:|---:|
| 0.25 | 41.467 | 0.000324 | 2019.8 |
| 0.5 | 21.121 | 0.002313 | 561.2 |
| 1.0 | 5.091 | 0.018587 | 102.6 |
| 2.0 | 2.285 | 0.126991 | 30.1 |
| 4.0 | 0.592 | 0.128112 | 30.0 |
| off | 0.4365 | 0.128112 | 30.0 |

θ=4 has already converged to the no-criterion result: at this tree depth every
sibling is accepted anyway.  The no-criterion version is therefore the
θ→∞ limit, not a separate accuracy regime.

![Opening-angle cost](results/figs/fig_theta_time.png)
![Accuracy/work trade-off](results/figs/fig_accuracy.png)
![Work per approach](results/figs/fig_interactions_approaches.png)

## MPI scaling, N=5000

BH with θ=1:

| ranks | time (s) | speedup | efficiency |
|---:|---:|---:|---:|
| 1 | 4.9403 | 1.00 | 1.000 |
| 2 | 2.5326 | 1.95 | 0.975 |
| 4 | 1.3331 | 3.71 | 0.926 |
| 8 | 0.7107 | 6.95 | 0.869 |
| 12 | 0.5011 | 9.86 | 0.822 |
| 24 | 0.2959 | 16.70 | 0.696 |
| 48 | 0.1931 | 25.58 | 0.533 |
| 96 | 0.1847 | 26.75 | 0.279 |

BH without opening criterion:

| ranks | time (s) | speedup | efficiency |
|---:|---:|---:|---:|
| 1 | 0.4375 | 1.00 | 1.000 |
| 2 | 0.2435 | 1.80 | 0.898 |
| 4 | 0.1583 | 2.76 | 0.691 |
| 8 | 0.1219 | 3.59 | 0.449 |
| 12 | 0.1063 | 4.12 | 0.343 |
| 24 | 0.0992 | 4.41 | 0.184 |
| 48 | 0.0962 | 4.55 | 0.095 |
| 96 | 0.0961 | 4.55 | 0.047 |

Direct:

| ranks | time (s) | speedup | efficiency |
|---:|---:|---:|---:|
| 1 | 44.6327 | 1.00 | 1.000 |
| 2 | 22.5300 | 1.98 | 0.991 |
| 4 | 11.6431 | 3.83 | 0.958 |
| 8 | 5.8446 | 7.64 | 0.955 |
| 12 | 3.9091 | 11.42 | 0.951 |
| 24 | 1.9854 | 22.48 | 0.937 |
| 48 | 1.0342 | 43.16 | 0.899 |
| 96 | 0.5563 | 80.23 | 0.836 |

Direct, symmetric pairs:

| ranks | time (s) | speedup | efficiency |
|---:|---:|---:|---:|
| 1 | 23.5201 | 1.00 | 1.000 |
| 2 | 11.8162 | 1.99 | 0.995 |
| 4 | 6.1617 | 3.82 | 0.954 |
| 8 | 3.1226 | 7.53 | 0.942 |
| 12 | 2.1099 | 11.15 | 0.929 |
| 24 | 1.0829 | 21.72 | 0.905 |
| 48 | 0.8479 | 27.74 | 0.578 |
| 96 | 0.4303 | 54.66 | 0.569 |

![Wall time](results/figs/fig_time.png)
![Speedup](results/figs/fig_speedup.png)
![Parallel efficiency](results/figs/fig_efficiency.png)

Direct scales almost ideally because its O(N²) force loop is so large that the
replicated tree and communication are negligible.  The accurate BH version
reaches only about 27× at 96 ranks.  The no-criterion variant has so little
force work left that overhead dominates after 8–12 ranks and it stops at about
4.5×.

The symmetric direct version is a useful warning about speedup definitions.  It
is faster than naive direct in absolute time everywhere (0.430 s vs 0.556 s at
96 ranks, 1.29×), but its *speedup* curve is lower because its one-rank
baseline is already 1.9× faster.  At 12 ranks the gain is close to the ideal 2×
(3.909 s → 2.110 s); at 48 and 96 ranks the `MPI_Allreduce` of the three
acceleration components grows and eats most of the pair-loop saving.  Compare
absolute times when the baseline changes, not only speedups.

### Where the BH time goes

| ranks | tree build (s) | force (s) | allgather (s) | total (s) |
|---:|---:|---:|---:|---:|
| 1 | 0.0365 | 4.8959 | 0.0080 | 4.9403 |
| 12 | 0.0413 | 0.4248 | 0.0323 | 0.5011 |
| 48 | 0.0413 | 0.1073 | 0.0407 | 0.1931 |
| 96 | 0.0411 | 0.0537 | 0.0849 | 0.1847 |

![Time breakdown](results/figs/fig_breakdown.png)

The replicated tree build is independent of the rank count (~0.041 s).  The
allgather grows with the number of ranks and overtakes the force loop at 96
ranks: at 96 ranks it is the largest single component.  This is the main
reason the accurate BH version flattens out.

## Problem-size scaling

BH with θ=1, wall time in seconds:

| N | 1 rank | 12 ranks | 96 ranks |
|---:|---:|---:|---:|
| 1000 | 0.2830 | 0.0375 | 0.0372 |
| 2000 | 1.0168 | 0.1152 | 0.0588 |
| 5000 | 4.9403 | 0.5011 | 0.1847 |
| 10000 | 14.0919 | 1.4058 | 0.3588 |
| 20000 | 30.9186 | 3.3939 | 0.9005 |

At `N=1000`, 12 and 96 ranks are equally fast: the fixed tree-build and
communication overhead dominates.  At `N=20000`, 96 ranks give about 34× over
one rank, and the parallel fraction is much healthier.

![Problem-size scaling](results/figs/fig_n_scaling.png)

Interactions per particle and step for the θ=1 tree, averaged over the 100-step
run:

| N | interactions / particle / step |
|---:|---:|
| 1000 | 141.6 |
| 2000 | 253.9 |
| 5000 | 445.5 |
| 10000 | 619.8 |
| 20000 | 670.1 |

![Interactions vs N](results/figs/fig_interactions_n.png)

The work per particle grows with N, but much more slowly than the O(N²) direct
method.  The count is independent of the rank count: at `N=5000` it is 446.648
for 1, 12 and 96 ranks, as it should be for a replicated-tree target split.

## Top-down variant

The top-down version is the cheapest sequential version: 0.1642 s instead of
5.091 s for θ=1, but its relative L2 error is 0.200 instead of 0.0186.  It uses
only 9.85 interactions per particle.  It is a deliberate approximation: each
child node receives the force from its seven siblings, evaluated at the
child's centre of mass, and adds it to the force inherited from its ancestors;
that sum is pushed down.  A leaf adds the exact intra-leaf forces.  It is
therefore a useful bound on how much the tree traversal can be simplified, not
an accurate replacement for the opening criterion.

It is sequential only here.  It could be parallelized with the same target
split: every rank would compute the (cheap) global push-down and then update
only its owned leaves, so the leaf force work would parallelize.  That was left
out to keep the comparison simple.

## Exercise 2 — uniform vs corner load imbalance

The corner configuration puts all particles in the lower 10% of the box in each
dimension (`[-30,-24]³`) and sets all initial velocities to zero.  The uniform
configuration uses the same zero velocities but the full box.  Both use BH
θ=1, `N=5000`, 100 steps.

At 96 ranks:

| distribution | split | time (s) | speedup vs 1 rank | slowest/avg force | slowest/avg interactions |
|---|---|---|---:|---:|---:|
| uniform | spatial slabs | 0.1353 | 25.4 | 1.20 | 1.20 |
| uniform | balanced slabs | 0.1359 | 24.8 | 1.22 | 1.23 |
| uniform | index | 0.1595 | 21.5 | 1.25 | 1.10 |
| corner | spatial slabs | 0.3996 | 6.3 | 11.47 | 11.28 |
| corner | balanced slabs | 0.1263 | 18.9 | 1.29 | 1.17 |
| corner | index | 0.1127 | 22.4 | 1.07 | 1.07 |
| uniform | tree order | 0.1414 | 21.9 | 1.39 | 1.40 |
| corner | tree order | 0.1177 | 19.2 | 1.38 | 1.37 |
| uniform | tree order, visited cost | 0.1522 | 20.3 | 1.60 | 1.65 |
| corner | tree order, visited cost | 0.1158 | 19.5 | 1.32 | 1.31 |

![Load-balance speedup](results/figs/fig_balance_speedup.png)
![Force and interaction imbalance, near-balanced splits](results/figs/fig_balance_imbalance.png)
![Spatial-slab force and interaction imbalance](results/figs/fig_balance_spatial.png)

Near-balanced splits use a linear 1–2.2 scale; the spatial slabs are shown separately with a 1–12 scale. Equal-width spatial slabs are catastrophic for the corner distribution: nearly
all particles lie in one slab, so one rank owns almost all targets and the
other ranks idle.  Both the force-loop time and the interaction count show the
same ~11× imbalance.  Equal-count slabs (1D ORB) and the simple contiguous
index split fix it; the index split is best here (0.113 s) and the balanced
slabs are close (0.126 s, the difference is small and partly locality).

The tree-order split is the more elaborate idea: after building the tree, walk
it depth-first and hand a whole subtree to the current rank when it still fits
into that rank's particle budget; if it does not fit, recurse, and split a leaf
at the rank boundary.  This is O(N), deterministic, and correct (a checksum of
the final state matched the index split).  It also fixes the corner case
(0.118 s instead of 0.400 s).  It does **not** beat the simpler index split,
because equal particle counts do not mean equal tree-traversal work: a subtree
near the dense centre costs more per particle than one at the edge.  The
measured force and interaction imbalance is still ~1.4×, versus 1.07× for the
index split.  The assignment itself is cheap; the residual imbalance is the
limitation of the `contained` particle count as a work estimate.  It is
recomputed every step, which is what a moving distribution would need; for the
zero-velocity corner/uniform ICs the assignment is effectively static, and the
cost is negligible (it is included in the reported `build` time).

A depth-weighted version was also tested: instead of particle count, each
subtree stores the sum of `leaf depth + 1` over its particles, which is cheap to
compute bottom-up, and the greedy assignment balances that cost.  It did **not**
improve the result: at 96 ranks it gave 0.1503 s / 1.61× imbalance for uniform
and 0.1336 s / 1.31× for corner (interaction imbalances 1.65× and 1.31×),
slightly worse than the particle-count tree.  Leaf depth is not a good proxy
for the number of accepted cells; that depends on local density and on where
the opening criterion cuts the tree.  A bias sweep in the same formula, `cost per particle = depth + b` for
`b = 0,1,2,4,8,16`, confirmed that the constant only interpolates toward the
particle-count split.  At 96 ranks the corrected sweep gave (uniform/corner)
`b=0`: 0.153/0.130 s, 1.65/1.51× force imbalance; `b=1`: 0.149/0.130,
1.61/1.36×; `b=2`: 0.148/0.123, 1.54/1.33×; `b=4`: 0.150/0.122, 1.58/1.53×;
`b=8`: 0.146/0.128, 1.50/1.76×; `b=16`: 0.147/0.131, 1.52/1.97×.  None beat the
particle-count tree (0.141/0.118 s, 1.39/1.38×).  A truly work-aware split
needs an interaction-count estimate, which is essentially the force traversal
itself.  We tried that next: after each force loop, every
leaf stores the sum of its particles' interaction counts for that step, and the
next step's assignment balances those sums (`TREE_ADAPTIVE`).  This is a direct
measurement of the previous step's work.  At 12 ranks it balanced almost
perfectly (force-loop imbalance 1.01 for both uniform and corner), but at 96
ranks it gave 1.97x / 1.91x and 0.178 s / 0.147 s, worse than the particle-count
tree (1.39x / 1.38x, 0.141 s / 0.118 s).  The interaction count only counts
accepted cells; it ignores rejected-node traversal and cache effects, which
matter once each rank owns only about 50 targets.  Counting the visited nodes
(accepted plus rejected) was the next estimate tried.  Each `add_force_tree`
call counts the node it enters, and a leaf adds its source particles; the
previous-step total is again used as the cost.  At 12 ranks this gave force
imbalances of 1.09 (uniform) and 1.05 (corner).  At 96 ranks it gave 0.152 s /
1.60x for uniform and 0.116 s / 1.32x for corner.  This is better than the
accepted-interaction count at 96 and slightly better than the particle-count
tree for the corner, but it is still behind the index split (0.113 s / 1.07x)
and worse than the particle-count tree for uniform.  The residual is the same:
node visits do not fully predict cache and floating-point cost, and the simple
index split is hard to beat for these ICs.

For the uniform distribution all splits are within about 18% of each other;
the spatial/balanced splits are slightly better than the index split, and the
tree split is slightly behind because of the same ~1.4× imbalance.
Without the opening criterion the ranking does not change: at 96 ranks the
index split is still best (uniform 0.103 s, 1.06× imbalance; corner 0.103 s,
1.27×).  Tree order gives 0.109 s/1.26× and 0.096 s/1.31×; visited gives
0.106 s/1.57× and 0.109 s/1.88×; adaptive gives 0.124 s/1.91× and 0.114 s/1.93×.
The force loop is now only ~4 ms, so the tree build, allgather, and the
assignment itself dominate; extra tree work cannot pay off.

![Without opening criterion: load imbalance](results/figs/fig_balance_off.png)


## Best 96-core numbers

- Exercise 1, accurate BH (θ=1): **0.1847 s**.
- Exercise 1, no-criterion BH: 0.0961 s, but with 12.8% relative L2 error; this
  is the fast/approximate variant, not the accurate result.
- Exercise 1, direct: 0.5563 s; direct with symmetric pairs: 0.4303 s.
- Exercise 2, corner distribution, best split (index): **0.1127 s**; balanced
  slabs: 0.1263 s; tree order: 0.1177 s.  (These runs use zero initial velocity
  and the corner IC, so they are not directly comparable to the Exercise 1
  number above.)

A note on communication: the allgather currently sends the whole `Particle`
struct (mass, position, velocity) as bytes.  A custom MPI datatype would avoid
the byte view but would not reduce the bytes; the mass is constant, so sending
only position and velocity would save about 14%.  The larger costs are the
collective latency and the replicated tree, not the datatype machinery.  For
symmetric direct the reduction is already a plain contiguous `double` buffer,
where a custom type would not help at all.

I could not access the Google Sheets document from this environment, so the
96-core entries still have to be pasted there.

## Reproducing

On the LCC3 login node, from `proseminar/06/david`:

```bash
module load openmpi/3.1.6-gcc-12.2.0-d2gmn55
bash tools/submit_matrix.sh main     # scaling, theta sweep, N sweep
bash tools/submit_matrix.sh bal      # Exercise 2
bash tools/submit_matrix.sh counts   # interaction counters
# after the jobs finish:
python3 tools/merge_results.py
python3 tools/make_figures.py
```

The scripts submit one job per (configuration, rank count), with three
repetitions inside each job; nothing is run on the login node.  Local accuracy
and count data are produced with:

```bash
bash tools/accuracy_sweep.sh
bash tools/n_count_sweep.sh
```

Raw benchmark files are in `results/raw/`, the merged table is
`results/summary.csv`, and all figures are in `results/figs/`.
