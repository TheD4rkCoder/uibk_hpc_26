#!/bin/bash
#SBATCH --partition=lva
#SBATCH --time=00:10:00
#SBATCH --exclusive
#SBATCH --nodes=1
#SBATCH --ntasks=4
#SBATCH --ntasks-per-node=4
#SBATCH --job-name=tree_check
#SBATCH --output=logs/tree_check_%j.out
#SBATCH --error=logs/tree_check_%j.err
module load openmpi/3.1.6-gcc-12.2.0-d2gmn55
echo INDEX
mpiexec -n 4 --map-by ppr:4:node --bind-to core ./bin/test_index_check
echo TREE
mpiexec -n 4 --map-by ppr:4:node --bind-to core ./bin/test_tree_check
