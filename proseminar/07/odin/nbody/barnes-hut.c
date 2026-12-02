#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <omp.h>



#ifndef OUTPUT
	#define OUTPUT 0
#endif


#define SPACE_SIZE 100.0
#define THETA 0.9        // Barnes-Hut opening angle: lower = more accurate, slower
#define SOFTENING 0.1

typedef struct {
	double x, y, z;
} triple;

typedef triple position;
typedef triple velocity;
typedef triple force;
typedef triple impulse;

typedef struct {
	double m;
	position pos;
	velocity v;
} body;

// ---- utility ----
double rand_val(double min, double max) {
	return (rand() / (double) RAND_MAX) * (max - min) + min;
}
triple triple_zero() { return (triple){0,0,0}; }
triple triple_rand() {
	return (triple){ rand_val(-SPACE_SIZE,SPACE_SIZE),
	                 rand_val(-SPACE_SIZE,SPACE_SIZE),
	                 rand_val(-SPACE_SIZE,SPACE_SIZE) };
}
void triple_print(triple t, FILE* f) { fprintf(f, "%f %f %f", t.x, t.y, t.z); }

void print_bodies(FILE* f, int timestamp, int N, body* B) {
	for(int i=0; i<N; i++) {
		triple_print(B[i].pos, f);
		fprintf(f, " %d\n", timestamp);
	}
}

#define eps     0.0001
#define abs(V)  (((V)<0)?-(V):(V))
#define min(A,B)(((A)<(B))?(A):(B))
#define ADD(T1,T2) (triple){(T1).x+(T2).x,(T1).y+(T2).y,(T1).z+(T2).z}
#define SUB(T1,T2) (triple){(T1).x-(T2).x,(T1).y-(T2).y,(T1).z-(T2).z}
#define MULS(T,S)  (triple){(T).x*(S),(T).y*(S),(T).z*(S)}
#define DIVS(T,S)  (triple){(T).x/(S),(T).y/(S),(T).z/(S)}
#define EQ(T1,T2)  (abs((T1).x-(T2).x)<eps && abs((T1).y-(T2).y)<eps && abs((T1).z-(T2).z)<eps)
#define SCALAR(T)  ((T).x*(T).x+(T).y*(T).y+(T).z*(T).z)

// ---- Octree ----

// Each octree node covers a cubic region.
// It's either a leaf (holds one body) or internal (holds 8 children + center-of-mass summary).

#define MAX_NODES (64*1024*1024)  // pre-allocated pool; increase if N is very large

typedef struct OctNode {
	// bounding box center and half-size
	double cx, cy, cz, half;

	// center-of-mass and total mass of everything in this node
	double com_x, com_y, com_z, total_m;

	// children indices (-1 = empty)
	int children[8];

	// if leaf: index into B[], else -1
	int body_idx;

	// 1 once the node has been subdivided
	int internal;

	// (2*half)^2 / THETA^2, precomputed opening criterion
	double crit;
} OctNode;

// Global node pool (avoids malloc per node, which would be very slow)
static OctNode pool[MAX_NODES];
static int* next_in_leaf;   // chain of bodies sharing one (tiny) leaf
static int pool_top = 0;

static inline int new_node(double cx, double cy, double cz, double half) {
	if(pool_top >= MAX_NODES) {
  		fprintf(stderr, "Octree pool exhausted\n");
 	   	exit(EXIT_FAILURE);
	}
	int idx = pool_top++;
	OctNode* n = &pool[idx];
	n->cx = cx; n->cy = cy; n->cz = cz; n->half = half;
	n->com_x = n->com_y = n->com_z = n->total_m = 0.0;
	for(int i=0;i<8;i++) n->children[i] = -1;
	n->body_idx = -1;
	n->internal = 0;
	n->crit = (2.0*half)*(2.0*half)/(THETA*THETA);
	return idx;
}

// Which octant does position (px,py,pz) fall into relative to node center?
static inline int octant(OctNode* n, double px, double py, double pz) {
	return ((px >= n->cx) ? 1 : 0) |
	       ((py >= n->cy) ? 2 : 0) |
	       ((pz >= n->cz) ? 4 : 0);
}

// Child center offset table
static const double off[8][3] = {
	{-1,-1,-1},{1,-1,-1},{-1,1,-1},{1,1,-1},
	{-1,-1, 1},{1,-1, 1},{-1,1, 1},{1,1, 1}
};

// Insert body b (index bi) into subtree rooted at node_idx
static void insert(int node_idx, body* B, int bi) {
    OctNode* n = &pool[node_idx];

    if(!n->internal && n->body_idx == -1) {
        n->body_idx = bi;   // empty leaf: store and done
        return;
    }

    if(n->body_idx != -1) {
        // occupied leaf: subdivide
        int old = n->body_idx;

		// GUARD: if bodies are too close to subdivide further, just keep one
        // (half below machine epsilon means further subdivision is meaningless)
        if(n->half < 1e-10) { next_in_leaf[bi] = n->body_idx; n->body_idx = bi; return; }

        n->body_idx = -1;
        n->internal = 1;
        int oct = octant(n, B[old].pos.x, B[old].pos.y, B[old].pos.z);
        double h2 = n->half * 0.5;
        if(n->children[oct] == -1)
            n->children[oct] = new_node(
                n->cx + off[oct][0]*h2,
                n->cy + off[oct][1]*h2,
                n->cz + off[oct][2]*h2, h2);
        insert(n->children[oct], B, old);
    }

    int oct = octant(n, B[bi].pos.x, B[bi].pos.y, B[bi].pos.z);
    double h2 = n->half * 0.5;
    if(n->children[oct] == -1)
        n->children[oct] = new_node(
            n->cx + off[oct][0]*h2,
            n->cy + off[oct][1]*h2,
            n->cz + off[oct][2]*h2, h2);
    insert(n->children[oct], B, bi);
}

// After building the octree, compute center-of-mass for each node
static void compute_com(int node_idx, body* B) {
    OctNode* n = &pool[node_idx];
    

    if(n->body_idx != -1) {
        // leaf: COM is just the body itself
        double m=0,x=0,y=0,z=0;
        for(int b = n->body_idx; b != -1; b = next_in_leaf[b]) {
            m += B[b].m; x += B[b].m*B[b].pos.x; y += B[b].m*B[b].pos.y; z += B[b].m*B[b].pos.z;
        }
        n->com_x = x/m; n->com_y = y/m; n->com_z = z/m; n->total_m = m;
        return;
    }

    n->com_x = n->com_y = n->com_z = n->total_m = 0.0;
    for(int c = 0; c < 8; c++) {
        if(n->children[c] == -1) continue;
        compute_com(n->children[c], B);
        OctNode* ch = &pool[n->children[c]];
        double new_m = n->total_m + ch->total_m;
        if(new_m > 0) {
            n->com_x = (n->com_x * n->total_m + ch->com_x * ch->total_m) / new_m;
            n->com_y = (n->com_y * n->total_m + ch->com_y * ch->total_m) / new_m;
            n->com_z = (n->com_z * n->total_m + ch->com_z * ch->total_m) / new_m;
            n->total_m = new_m;
        }
    }
}

static int* order; static int order_n;
static void collect(int ni) {
	OctNode* n = &pool[ni];
	if(n->body_idx != -1) { for(int b=n->body_idx; b!=-1; b=next_in_leaf[b]) order[order_n++] = b; return; }
	for(int c=0;c<8;c++) if(n->children[c]!=-1) collect(n->children[c]);
}

static void compute_force(int root, body* B, int j, double* fx, double* fy, double* fz) {
	int stack[1024]; int sp = 0;
	stack[sp++] = root;
	const double px = B[j].pos.x, py = B[j].pos.y, pz = B[j].pos.z;
	double ax = 0, ay = 0, az = 0;
	while(sp) {
		const OctNode* n = &pool[stack[--sp]];
		double dx = n->com_x - px, dy = n->com_y - py, dz = n->com_z - pz;
		double r2 = dx*dx + dy*dy + dz*dz + SOFTENING*SOFTENING;
		if(n->body_idx != -1) {
			// leaf: direct interaction with every body in it (except self)
			for(int b = n->body_idx; b != -1; b = next_in_leaf[b]) {
				if(b == j) continue;
				double ex = B[b].pos.x-px, ey = B[b].pos.y-py, ez = B[b].pos.z-pz;
				double e2 = ex*ex+ey*ey+ez*ez+SOFTENING*SOFTENING;
				double s = B[b].m / (e2*sqrt(e2));
				ax += ex*s; ay += ey*s; az += ez*s;
			}
		} else if(n->crit < r2) {
			double s = n->total_m / (r2*sqrt(r2));
			ax += dx*s; ay += dy*s; az += dz*s;
		} else {
			for(int c = 0; c < 8; c++)
				if(n->children[c] != -1) stack[sp++] = n->children[c];
		}
	}
	double m = B[j].m;
	*fx = ax*m; *fy = ay*m; *fz = az*m;
}

// ---- main ----

int main(int argc, char* argv[]) {
	if(argc != 3) {
		fprintf(stderr, "Usage: %s <N> <steps>\n", argv[0]);
		return EXIT_FAILURE;
	}

	int N = atoi(argv[1]);
	int M = atoi(argv[2]);

	body* B = malloc(sizeof(body)*N);
	force* F = malloc(sizeof(force)*N);
	next_in_leaf = malloc(sizeof(int)*N);
	order = malloc(sizeof(int)*N);
	for(int i=0;i<N;i++) next_in_leaf[i] = -1;

	#if OUTPUT
		FILE* f = fopen("data.dat", "w");
	#endif

	for(int i=0; i<N; i++) {
		B[i].m   = rand_val(1.0, 2.0);
		B[i].pos = triple_rand();
		B[i].v   = triple_zero();
	}

	#if OUTPUT
		print_bodies(f, 0, N, B);
	#endif

	double start = omp_get_wtime();

	for(int i=1; i<=M; i++) {

		// ---- build octree ----
		pool_top = 0;
		// root = bounding cube of all bodies (bodies drift out of the initial space)
		double lo[3]={INFINITY,INFINITY,INFINITY}, hi[3]={-INFINITY,-INFINITY,-INFINITY};
		for(int j=0;j<N;j++) {
			double p[3]={B[j].pos.x,B[j].pos.y,B[j].pos.z};
			for(int d=0;d<3;d++){ if(p[d]<lo[d]) lo[d]=p[d]; if(p[d]>hi[d]) hi[d]=p[d]; }
		}
		double half = 0;
		for(int d=0;d<3;d++) half = fmax(half, 0.5*(hi[d]-lo[d]));
		half = half*1.001 + 1e-9;
		int root = new_node(0.5*(lo[0]+hi[0]), 0.5*(lo[1]+hi[1]), 0.5*(lo[2]+hi[2]), half);
		for(int j=0; j<N; j++) next_in_leaf[j] = -1;
		for(int j=0; j<N; j++)
			if(B[j].m > 0)
				insert(root, B, j);

        compute_com(root, B);

		// ---- compute forces ----
		// process bodies in tree order: neighbouring bodies walk nearly the same
		// tree path -> much better cache and branch-predictor behaviour
		order_n = 0; collect(root);
		for(int jj=0; jj<order_n; jj++) {
			int j = order[jj];
			double fx=0, fy=0, fz=0;
			compute_force(root, B, j, &fx, &fy, &fz);
			F[j] = (force){fx, fy, fz};
		}

		// ---- apply forces ----
		for(int j=0; j<N; j++) {
			B[j].v   = ADD(B[j].v,   DIVS(F[j], B[j].m));
			B[j].pos = ADD(B[j].pos, B[j].v);
		}

		#if OUTPUT
			print_bodies(f, i, N, B);
			fprintf(f,"\n\n");
		#endif
	}

	double end = omp_get_wtime();
	fprintf(stderr, "Execution time(s): %f\n", end - start);

	#if OUTPUT
		fclose(f);
	#endif

	// verify: total impulse must be zero
	impulse sum = triple_zero();
	for(int i=0; i<N; i++)
		sum = ADD(sum, MULS(B[i].v, B[i].m));

	int ok = EQ(sum, triple_zero());
	printf("Verification: %s\n", ok ? "OK" : "ERR");
	if(!ok) {
		triple_print(sum, stdout);
		printf(" ideally should be (0,0,0) but since barnes-hut is an approximation, it may not be exactly zero\n");
		return EXIT_FAILURE;
	}

	free(B); free(F);
	return EXIT_SUCCESS;
}
