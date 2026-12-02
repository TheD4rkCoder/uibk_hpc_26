# Assignment 7 — One-sided MPI

N-body simulation extended with one-sided MPI. Based on Assignment 6 code; only communication phase changes.

---

## Changes from Assignment 6

Assignment 6 used `MPI_Isend` / `MPI_Irecv` (two-sided, non-blocking).
Assignment 7 adds one-sided modes at compile time:

| Flag | Mode | Sync |
|------|------|------|
| *(none)* | two-sided bulk | `MPI_Isend` / `MPI_Irecv` |
| `ONE_SIDED` | active-target fence | `MPI_Win_fence` |
| `ONE_SIDED_LOCK` | passive-target lock | `MPI_Win_lock_all` / `MPI_Win_unlock_all` |
| `ONE_SIDED_PP` | active-target fence | `MPI_Win_fence`, one `MPI_Get` per particle |
| `TWO_SIDED_PP` | two-sided per-particle | one `MPI_Isend` / `MPI_Irecv` per particle |

`ONE_SIDED` (fence, bulk) is primary one-sided mode. Lock and per-particle modes added for comparison. Tree build, force, ownership, load balance stay identical to Assignment 6.

---

## Build

```bash
module load openmpi/3.1.6-gcc-12.2.0-d2gmn55

# Two-sided baseline
make BIN=bin/ts_bh CXX=mpicxx EXTRA="-DMPI -DOPENING_CRITERION -DTHETA=1.0"

# One-sided fence
make BIN=bin/os_bh CXX=mpicxx EXTRA="-DMPI -DOPENING_CRITERION -DTHETA=1.0 -DONE_SIDED"

# One-sided lock
make BIN=bin/lock_bh CXX=mpicxx EXTRA="-DMPI -DOPENING_CRITERION -DTHETA=1.0 -DONE_SIDED_LOCK"
```

Sequential build without `-DMPI` still works unchanged.

```bash
./tools/submit_matrix.sh all   # submit all configs x rank counts
python3 tools/merge_results.py # results/raw/ -> results/summary.csv
python3 tools/make_figures.py  # write results/figs/*.png
```

---

## Design & Why This One-Sided Method

### Active-target fence (`-DONE_SIDED`)

Each rank exposes its receive buffer as an RMA window:

```cpp
MPI_Win_create(recv.data(), static_cast<MPI_Aint>(n * sizeof(Particle)), 1,
               MPI_INFO_NULL, MPI_COMM_WORLD, &win);
```

Each timestep packs owned particles into `send` and pushes them to all other ranks between fences:

```cpp
MPI_Win_fence(MPI_MODE_NOPRECEDE, win);
if (counts[rank] > 0) {
    for (int r = 0; r < size; ++r) {
        if (r == rank) continue;
        MPI_Put(send.data(), byte_counts[rank], MPI_BYTE, r, byte_displs[rank],
                byte_counts[rank], MPI_BYTE, win);
    }
}
MPI_Win_fence(MPI_MODE_NOSTORE | MPI_MODE_NOPUT | MPI_MODE_NOSUCCEED, win);
```

Why fence as primary method: N-body communication here is bulk all-to-all every timestep. Every rank needs data from every other rank at same synchronization point, so `MPI_Win_fence` matches timestep structure directly with minimal code change and zero target-rank bookkeeping.

### Passive-target lock (`-DONE_SIDED_LOCK`)

Origin locks each target with `MPI_Win_lock(MPI_LOCK_SHARED, r, 0, win)`, issues `MPI_Put`, then calls `MPI_Win_unlock(r, win)`, bracketed by `MPI_Barrier(MPI_COMM_WORLD)`. No target-side RMA sync needed, but per-target lock/unlock + barriers cost more than fence at scale.

### Per-particle (`-DONE_SIDED_PP` / `-DTWO_SIDED_PP`)

Issues one `MPI_Put` or `MPI_Isend`/`MPI_Irecv` per particle instead of one bulk transfer per rank. Included to show message-rate overhead.

---

## Results

### Two-sided vs One-sided (N = 5000, 100 steps)

Two-sided bulk is **~14x faster** than one-sided fence at 96 ranks.

| Config | r=1 | r=12 | r=96 |
|--------|-----|------|------|
| BH θ=1, two-sided (`ts_bh_t1`) | 4.94 s | 0.50 s | **0.18 s** |
| BH θ=1, fence (`os_bh_t1`) | 4.93 s | 0.76 s | 2.49 s |
| BH θ=1, lock (`lock_bh_t1`) | 4.94 s | 0.83 s | 3.78 s |
| BH θ=1, two-sided pp (`tspp_bh_t1`) | 4.92 s | 1.48 s | 2.15 s |
| BH θ=1, fence pp (`ospp_bh_t1`) | 4.94 s | 1.65 s | 5.49 s |

Why two-sided wins:
- N-body communication is all-to-all every step.
- `MPI_Isend`/`MPI_Irecv` overlaps pairwise transfers in parallel (comm = 0.08 s at 96 ranks).
- `MPI_Win_fence` serializes RMA behind collective epoch barrier (comm = 2.39 s at 96 ranks).
- `MPI_Win_lock_all`/`unlock_all` flushes all targets on origin (comm = 3.69 s at 96 ranks).
- Per-particle calls hit message-rate ceiling: at N=5000, 96 ranks (~52 particles/rank), each rank issues ~4940 individual calls per step (comm = 2.04 s two-sided pp, 5.39 s fence pp).

### Figures

#### Wall time vs ranks
![wall time](results/figs/fig_time.png)

Two-sided (solid) scales down across all variants. Fence (dashed) turns upward past 12–24 ranks because comm grows faster than compute shrinks.

#### Speedup and efficiency
![speedup](results/figs/fig_speedup.png)
![efficiency](results/figs/fig_efficiency.png)

- `ts_bh_t1` reaches ~28x speedup at 96 ranks (~29 % efficiency).
- `os_bh_t1` peaks near 8 ranks then drops.
- `bh_off` scales flatter in speedup because O(N^2) force work has no tree-traversal load imbalance, though absolute time stays small.

#### Time breakdown
![breakdown](results/figs/fig_breakdown.png)

Two-sided comm stays small at 96 ranks. Fence comm dominates from 24 ranks onward.

#### Communication modes
![comm modes](results/figs/fig_comm_modes.png)

Comm time at 96 ranks (worst to best):
1. fence per-particle (`ospp_bh_t1`): 5.39 s
2. lock bulk (`lock_bh_t1`): 3.69 s
3. fence bulk (`os_bh_t1`): 2.39 s
4. two-sided per-particle (`tspp_bh_t1`): 2.04 s
5. **two-sided bulk (`ts_bh_t1`): 0.08 s**

#### N scaling
![n scaling](results/figs/fig_n_scaling.png)

Dashed 0.1 s line marks 10 s budget scaled from 10 000 steps to 100 steps. Two-sided stays below line through N=2000 (0.063 s) and crosses between N=2500 and N=3000. Fence already exceeds 0.1 s at N=5000.

#### Direct N-body
![direct](results/figs/fig_direct.png)

`ts_direct` reaches ~81x speedup at 96 ranks (0.55 s vs 44.58 s at r=1). `os_direct` reaches only ~16x (2.85 s vs 44.58 s at r=1) because all-to-all fence overhead eats the gain.

---

## Max particles in < 10 s on 96 ranks (10 000 steps)

Measured with `ts_bh_t1` (fastest config), 96 ranks, 10 000 steps:

| N | Wall time | Build | Force | Comm | Under 10 s |
|---|-----------|-------|-------|------|------------|
| 2500 | 9.08 s | 2.35 s | 3.18 s | 3.53 s | yes |
| 3000 | 11.10 s | 2.96 s | 4.27 s | 3.87 s | no |
| 3500 | 13.52 s | 3.52 s | 5.08 s | 4.90 s | no |

Max N entered in spreadsheet: **2500** (note: N=2600 ran 11.04 s in interactive test).

---

## Lecture (`07_mpi_advanced_2`) concepts used

- **One-sided communication / RMA**: `MPI_Win_create` (expose receive buffer as window) and `MPI_Put` (push owned particle slices to remote ranks; `MPI_Accumulate` for `direct_sym`).
- **Active-target synchronization**: `MPI_Win_fence` with `MPI_MODE_NOPRECEDE` / `MPI_MODE_NOSTORE | MPI_MODE_NOPUT | MPI_MODE_NOSUCCEED` epoch assertions (primary `ONE_SIDED` mode). Post/Start/Complete/Wait not used because all-to-all exchange needs every rank anyway.
- **Passive-target synchronization**: `MPI_Win_lock(MPI_LOCK_SHARED, ...)` / `MPI_Win_unlock` (`ONE_SIDED_LOCK` mode) for origin-only synchronization comparison.
- **Performance caveat from lecture**: lecture notes one-sided is not automatically faster than two-sided and can hurt if synchronization serializes transfers. LCC3 results confirm this directly.
