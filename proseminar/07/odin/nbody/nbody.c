#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <omp.h>

// This code is copied from the lecture "Performance Oriented Computing" by Peter Thoman




#define SPACE_SIZE 100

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

    if (argc != 3) {
        fprintf(stderr, "Usage: %s <number of bodies> <number of steps>\n", argv[0]);
        return EXIT_FAILURE;
    }

    int N = atoi(argv[1]);
    int M = atoi(argv[2]);
    body* B = malloc(sizeof(body)*N); // the bodies
    force* F = malloc(sizeof(force)*N); // the forces

    #ifdef OUTPUT
        FILE* f =fopen("data.dat", "w");
    #endif
	// distribute bodies in space (randomly)
	for(int i=0; i<N; i++) {
		B[i].m = rand_val(1.0, 2.0);
		B[i].pos = triple_rand();
		B[i].v   = triple_zero();
	}

    #ifdef OUTPUT
        print_bodies(f,0,N,B);
    #endif

    double start = omp_get_wtime();
	// run simulation for M steps
	for(int i=1; i<=M; i++) {
		
		// set forces to zero
		for(int j=0; j<N; j++) {
			F[j] = triple_zero();
		}

		// compute forces for each body (very naive)
		for(int j=0; j<N; j++) {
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
					F[j] = ADD(F[j], cur);
				}
			}
		}

		// apply forces
		for(int j=0; j<N; j++) {
			// update speed
			//		F = m * a
			//		a = F / m		// m=1
			//		v' = v + a
			B[j].v = ADD(B[j].v, DIVS(F[j], B[j].m));

			// update position
			//		pos = pos + v * dt		// dt = 1
			B[j].pos = ADD(B[j].pos, B[j].v);
		}

        #ifdef OUTPUT
            print_bodies(f, i, N, B);
            fprintf(f, "\n\n");
        #endif

	}
    double end = omp_get_wtime();
    fprintf(stderr, "Execution time(s): %f\n", end - start);

    #ifdef OUTPUT
        fclose(f);
    #endif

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
		return EXIT_FAILURE;
	}

	return EXIT_SUCCESS;
}
