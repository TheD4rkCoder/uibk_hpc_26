#!/bin/bash
#SBATCH --partition=lva
#SBATCH --job-name=benchmark
#SBATCH --exclusive

# Usage: sbatch [--nodes=X --ntasks=R] execution_script.sh <iterations> <threads> <program> <bodies> <steps> [ranks]
# If ranks is given, the program is launched with mpiexec -n <ranks> and the
# result file uses the rank count in place of the thread count.

iterations=$1

export OMP_NUM_THREADS=$2

program=$3
bodies=$4
time_steps=$5
ranks=$6

mkdir -p results

if [ -n "$ranks" ]; then
    module load openmpi/3.1.6-gcc-12.2.0-d2gmn55
    launcher="mpiexec -n $ranks --map-by core --bind-to core"
    procs=$ranks
else
    launcher=""
    procs=$2
fi

file=results/$(basename $program)_${procs}_${bodies}_${time_steps}.txt
echo "" > $file

for ((i=1;i<=iterations;i++))
do
    $launcher $program $bodies $time_steps 2>> $file
done
