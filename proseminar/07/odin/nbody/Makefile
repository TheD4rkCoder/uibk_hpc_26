CC=gcc
MPICC=mpicc
CFLAGS=-fopenmp -Ofast -std=gnu11 -lm -g
MPICFLAGS=-fopenmp -Ofast -std=gnu11 -lm -g

.PHONY: all clean

# one-sided variants with different MPI_Win_fence assertions
ONE_SIDED = nbody_mpi_one_sided nbody_mpi_one_sided_epoch nbody_mpi_one_sided_local nbody_mpi_one_sided_all \
            barnes-hut_mpi_one_sided barnes-hut_mpi_one_sided_epoch barnes-hut_mpi_one_sided_local barnes-hut_mpi_one_sided_all

PROGRAMS = nbody barnes-hut nbody-generate nbody_mpi barnes-hut_mpi $(ONE_SIDED)

all: $(PROGRAMS)

nbody: nbody.c
	$(CC) $(CFLAGS) -o nbody nbody.c

barnes-hut: barnes-hut.c
	$(CC) $(CFLAGS) -pg -march=native -o barnes-hut barnes-hut.c

nbody-generate: barnes-hut.c
	$(CC) $(CFLAGS) -DOUTPUT -o nbody-generate barnes-hut.c

# on the cluster: module load openmpi/3.1.6-gcc-12.2.0-d2gmn55 before make
nbody_mpi: nbody_mpi.c
	$(MPICC) $(MPICFLAGS) -march=native -o nbody_mpi nbody_mpi.c

nbody_mpi_load_imbalance: nbody_mpi.c
	$(MPICC) $(MPICFLAGS) -march=native -DLOAD_IMBALANCE -o nbody_mpi_load_imbalance nbody_mpi.c 

barnes-hut_mpi: barnes-hut_mpi.c
	$(MPICC) $(MPICFLAGS) -march=native -o barnes-hut_mpi barnes-hut_mpi.c

barnes-hut_mpi_load_imbalance: barnes-hut_mpi.c
	$(MPICC) $(MPICFLAGS) -march=native -DLOAD_IMBALANCE -o barnes-hut_mpi_load_imbalance barnes-hut_mpi.c

# Fence assertions per variant (FENCE_OPEN / FENCE_MID / FENCE_CLOSE):
#   (plain)  0 / 0 / 0
#   _epoch   NOPRECEDE / 0 / NOSUCCEED          -> no RMA before the first / after the last fence of a step
#   _local   0 / NOSTORE|NOPUT / NOPUT          -> no local stores / no puts in the get epoch, no puts until the next step
#   _all     NOPRECEDE / NOSTORE|NOPUT / NOSUCCEED|NOPUT
EPOCH_FLAGS = -DFENCE_OPEN=MPI_MODE_NOPRECEDE -DFENCE_CLOSE=MPI_MODE_NOSUCCEED
LOCAL_FLAGS = '-DFENCE_MID=(MPI_MODE_NOSTORE|MPI_MODE_NOPUT)' -DFENCE_CLOSE=MPI_MODE_NOPUT
ALL_FLAGS   = -DFENCE_OPEN=MPI_MODE_NOPRECEDE '-DFENCE_MID=(MPI_MODE_NOSTORE|MPI_MODE_NOPUT)' \
              '-DFENCE_CLOSE=(MPI_MODE_NOSUCCEED|MPI_MODE_NOPUT)'

nbody_mpi_one_sided: nbody_mpi_one_sided.c
	$(MPICC) $(MPICFLAGS) -march=native -o $@ $<

nbody_mpi_one_sided_epoch: nbody_mpi_one_sided.c
	$(MPICC) $(MPICFLAGS) -march=native $(EPOCH_FLAGS) -o $@ $<

nbody_mpi_one_sided_local: nbody_mpi_one_sided.c
	$(MPICC) $(MPICFLAGS) -march=native $(LOCAL_FLAGS) -o $@ $<

nbody_mpi_one_sided_all: nbody_mpi_one_sided.c
	$(MPICC) $(MPICFLAGS) -march=native $(ALL_FLAGS) -o $@ $<

barnes-hut_mpi_one_sided: barnes-hut_mpi_one_sided.c
	$(MPICC) $(MPICFLAGS) -march=native -o $@ $<

barnes-hut_mpi_one_sided_epoch: barnes-hut_mpi_one_sided.c
	$(MPICC) $(MPICFLAGS) -march=native $(EPOCH_FLAGS) -o $@ $<

barnes-hut_mpi_one_sided_local: barnes-hut_mpi_one_sided.c
	$(MPICC) $(MPICFLAGS) -march=native $(LOCAL_FLAGS) -o $@ $<

barnes-hut_mpi_one_sided_all: barnes-hut_mpi_one_sided.c
	$(MPICC) $(MPICFLAGS) -march=native $(ALL_FLAGS) -o $@ $<

clean:
	rm -f $(PROGRAMS) data.dat 
