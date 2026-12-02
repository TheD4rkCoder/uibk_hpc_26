import subprocess

num_cores = 12  # cores per node on the lva partition

programs = []  # sequential runs already done: ["./barnes-hut"]
cores = [1]
iterations = 5
bodies = [100, 500, 1000, 5000]
steps = [10, 50, 100, 200, 500]

# MPI version: ranks in powers of two, capped at 96 (= 8 full nodes)
# mpi_programs = ["./nbody_mpi", "./nbody_mpi_load_imbalance", "barnes-hut_mpi", "barnes-hut_mpi_load_imbalance"]
# mpi_programs = ["barnes-hut_mpi", "barnes-hut_mpi_load_imbalance"]
# naive two-sided MPI version vs. one-sided variants (fence assertions, see Makefile)
mpi_programs = [
    "./barnes-hut_mpi",
    "./barnes-hut_mpi_one_sided",
    "./barnes-hut_mpi_one_sided_epoch",
    "./barnes-hut_mpi_one_sided_local",
    "./barnes-hut_mpi_one_sided_all",
]
mpi_ranks = [1, 4, 12, 24, 48, 96]
mpi_bodies = [100, 500, 1000, 5000]
mpi_steps = [50, 100, 200]


for p in programs:
    for c in cores:
        for body in bodies:
            for step in steps:
                subprocess.run([
                    "sbatch",
                    "execution_script.sh",
                    str(iterations),
                    str(c),
                    p,
                    str(body),
                    str(step)
                ])

for mpi_program in mpi_programs:
    for r in mpi_ranks:
        nodes = (r + num_cores - 1) // num_cores
        for body in mpi_bodies:
            for step in mpi_steps:
                subprocess.run([
                    "sbatch",
                    f"--nodes={nodes}",
                    f"--ntasks={r}",
                    "execution_script.sh",
                    str(iterations),
                    "1",
                    mpi_program,
                    str(body),
                    str(step),
                    str(r)
                ])
