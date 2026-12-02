#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <math.h>
#include <omp.h>
#include <mpi.h>





#define SPACE_SIZE 100
// assertions for the three fences of one exchange step (see Makefile variants)
//   FENCE_OPEN : before the Puts into rank 0
//   FENCE_MID  : between the Puts and the Gets
//   FENCE_CLOSE: after the Gets
#ifndef FENCE_OPEN
#define FENCE_OPEN 0
#endif
#ifndef FENCE_MID
#define FENCE_MID 0
#endif
#ifndef FENCE_CLOSE
#define FENCE_CLOSE 0
#endif

// the type used to represent a triple of doubles
typedef struct {
	double x, y, z;
} triple;


// the types used to model position, speed and forces
typedef triple position;
typedef triple velocity;
typedef triple force;
typedef triple impulse;

// the type used to model one body
typedef struct {
	double m;			// the mass of the body
	position pos;		// the position in space
	velocity v;			// the velocity of the body
} body;

// Blocklengths for the MPI datatype for a body
int blocklengths[3] = {1, 3, 3};
// Types for the MPI datatype for a body
MPI_Datatype types[3] = {
	MPI_DOUBLE,
	MPI_DOUBLE, 
	MPI_DOUBLE
};

void create_body_type(MPI_Datatype *body_type) {
	MPI_Aint displacements[3];
	displacements[0] = offsetof(body, m);
	displacements[1] = offsetof(body, pos);
	displacements[2] = offsetof(body, v);

	MPI_Type_create_struct(
		3,
		blocklengths,
		displacements,
		types,
		body_type
	);

	MPI_Type_commit(body_type);
}



// ----- utility functions ------
double rand_val(double min, double max) {
	return (rand() / (double) RAND_MAX) * (max - min) + min;
}

triple triple_zero() {
	return (position) {0.0, 0.0, 0.0};
}

triple triple_rand() {
	return (position) {
		rand_val(-SPACE_SIZE,SPACE_SIZE),
		rand_val(-SPACE_SIZE,SPACE_SIZE),
		rand_val(-SPACE_SIZE,SPACE_SIZE)
	};
}

triple triple_rand_corner() {
	return (position) {
		rand_val(SPACE_SIZE - (SPACE_SIZE * 0.1),SPACE_SIZE),
		rand_val(SPACE_SIZE - (SPACE_SIZE * 0.1),SPACE_SIZE),
		rand_val(SPACE_SIZE - (SPACE_SIZE * 0.1),SPACE_SIZE)
	};
}

void triple_print(triple t, FILE* f) {
	fprintf(f, "%f %f %f\n", t.x, t.y, t.z);
}

void print_bodies(FILE* f, int timestamp, int N, body* B) {
    for(int i=0; i<N; i++) {
        triple_print(B[i].pos, f);
    }
}

// some operators
#define eps 0.0001
#define abs(V) (((V)<0)?-(V):(V))
#define min(A,B) (((A)<(B))?(A):(B))

#define ADD(T1,T2) 		(triple) { (T1).x + (T2).x, (T1).y + (T2).y, (T1).z + (T2).z }
#define SUB(T1,T2) 		(triple) { (T1).x - (T2).x, (T1).y - (T2).y, (T1).z - (T2).z }
#define DIV(T1,T2) 		(triple) { (T1).x / (T2).x, (T1).y / (T2).y, (T1).z / (T2).z }

#define MULS(T,S) 		(triple) { (T).x * (S), (T).y * (S), (T).z * (S) }
#define DIVS(T,S) 		(triple) { (T).x / (S), (T).y / (S), (T).z / (S) }

#define EQ(T1,T2) 		(abs((T1).x-(T2).x) < eps && abs((T1).y-(T2).y) < eps && abs((T1).z-(T2).z) < eps)

#define ABS(T)			sqrt((T).x*(T).x + (T).y*(T).y + (T).z*(T).z)

#define NORM(T) 		MULS(T,(1/ABS(T)))

// --- main ----

int main(int argc, char* argv[]) {
    MPI_Init(&argc, &argv);

	int num_ranks, rank;
	MPI_Comm_size(MPI_COMM_WORLD, &num_ranks);
	MPI_Comm_rank(MPI_COMM_WORLD, &rank);

    if (argc != 3) {
        if (rank == 0)
            fprintf(stderr, "Usage: %s <number of bodies> <number of steps>\n", argv[0]);
        MPI_Finalize();
        return EXIT_FAILURE;
    }

	MPI_Datatype MPI_BODY;
	create_body_type(&MPI_BODY);

    int N = atoi(argv[1]);
    int M = atoi(argv[2]);
    body* B = malloc(sizeof(body)*N); // the bodies

	int num_bodies_per_rank = N / num_ranks;
	int remainder = N % num_ranks;
	num_bodies_per_rank += (rank < remainder) ? 1 : 0;
	int start_index = rank * (N / num_ranks) + min(rank, remainder);
    force* F = malloc(sizeof(force)*num_bodies_per_rank); // the forces


    #ifdef OUTPUT
        // only rank 0 writes the trajectory
        FILE* f = (rank == 0) ? fopen("data.dat", "w") : NULL;
    #endif
	// distribute bodies in space (randomly)
	#ifndef LOAD_IMBALANCE
	if (rank == 0) {
		srand(42);
		for(int i=0; i<N; i++) {
			B[i].m = rand_val(1.0, 2.0);
			B[i].pos = triple_rand();
			B[i].v   = triple_zero();
		}
	}
	#else
	if (rank == 0) {
		srand(42);
		for(int i=0; i<N; i++) {
			B[i].m = rand_val(1.0, 2.0);
			B[i].pos = triple_rand_corner();
			B[i].v   = triple_zero();
		}
	}
	#endif

	MPI_Bcast(B, N, MPI_BODY, 0, MPI_COMM_WORLD);
    #ifdef OUTPUT
        if (rank == 0) print_bodies(f,0,N,B);
    #endif
	
	int counts[num_ranks];
	for (int i=0; i<num_ranks; i++) {
		counts[i] = N / num_ranks + (i < remainder ? 1 : 0);
	}

	int displacements[num_ranks];
	for (int i=0; i<num_ranks; i++) {
		displacements[i] = i * (N / num_ranks) + min(i, remainder);
	}
	
	MPI_Win window;
	MPI_Win_create(
		B,
		N * sizeof(body), 
		sizeof(body), 
		MPI_INFO_NULL, 
		MPI_COMM_WORLD, 
		&window
	);

	MPI_Barrier(MPI_COMM_WORLD);
    double start = MPI_Wtime();
	// run simulation for M steps
	for(int i=1; i<=M; i++) {
		// set forces to zero
		for(int j=0; j<num_bodies_per_rank; j++) {
			F[j] = triple_zero();
		}

		// compute forces for each body (very naive)
		for(int j=start_index; j<start_index+num_bodies_per_rank; j++) {
			for(int k=0; k<N; k++) {

				if(j!=k) {
					// compute distance vector
					triple dist = SUB(B[k].pos, B[j].pos);

					// compute absolute distance
					double r = ABS(dist);
				
					// compute strength of force (G = 1 (who cares))
					//			F = G * (m1 * m2) / r^2
					double f = (B[j].m * B[k].m) / (r*r);

					// compute current contribution to force
					double s = f / r;
					force cur = MULS(dist,s);

					// accumulate force
					F[j-start_index] = ADD(F[j-start_index], cur);
				}
			}
		}

		// apply forces
		for(int j=start_index; j<start_index+num_bodies_per_rank; j++) {
			B[j].v = ADD(B[j].v, DIVS(F[j-start_index], B[j].m));
			B[j].pos = ADD(B[j].pos, B[j].v);
		}

		// put all bodies into the array of rank 0
		MPI_Win_fence(FENCE_OPEN, window);
		if (rank != 0) {
			MPI_Put(
				B + start_index,
				num_bodies_per_rank, 
				MPI_BODY, 
				0, 
				start_index, 
				num_bodies_per_rank, 
				MPI_BODY, 
				window
			);
		}
		MPI_Win_fence(FENCE_MID, window);
		// get all bodies from rank 0
		if (rank != 0) {
			MPI_Get(
				B,
				N,
				MPI_BODY,
				0,
				0,
				N,
				MPI_BODY,
				window
			);
		}
		MPI_Win_fence(FENCE_CLOSE, window);
		#ifdef OUTPUT
            if (rank == 0) {
                print_bodies(f, i, N, B);
                fprintf(f, "\n\n");
            }
        #endif
	}
	MPI_Barrier(MPI_COMM_WORLD);
    double end = MPI_Wtime();
    // only rank 0 reports, otherwise every run produces num_ranks timings
    if (rank == 0)
        fprintf(stderr, "Execution time(s): %f\n", end - start);

    #ifdef OUTPUT
        if (rank == 0) fclose(f);
    #endif

	if (rank == 0) {

		// check result (impulse has to be zero)
		impulse sum = triple_zero();
		for(int i=0; i<N; i++) {
			// impulse = m * v
			sum = ADD(sum, MULS(B[i].v,B[i].m));
		}
		int success = EQ(sum, triple_zero());

		printf("Verification: %s\n", ((success)?"OK":"ERR"));
		if (!success) {
			triple_print(sum, stdout); printf(" should be (0,0,0)\n");
		}
	}

	free(B);
	free(F);

	MPI_Type_free(&MPI_BODY);
	MPI_Win_free(&window);
	MPI_Finalize();

	return EXIT_SUCCESS;
}
