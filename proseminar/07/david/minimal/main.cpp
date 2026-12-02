// Minimal Barnes-Hut (theta = 1.0) N-body with one-sided MPI (MPI_Win_fence + MPI_Put).
// Stripped to a single approach for reading/learning one-sided RMA communication.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <vector>

#include <mpi.h>

#ifndef N_PARTICLES
#define N_PARTICLES 5000
#endif
#ifndef N_TIMESTEPS
#define N_TIMESTEPS 100
#endif

constexpr int LEAF_CAP = 32;
constexpr int MAX_DEPTH = 48;
constexpr double THETA = 1.0;
constexpr double SOFTENING_SQR = 0.2 * 0.2;

struct Body {
	double mass;
	double pos[3];
};

struct Particle {
	Body base;
	double vel[3];
};

struct TreeNode {
	Body base{};
	TreeNode* children[8]{};
	Particle* particles[LEAF_CAP]{};
	int particle_count = 0;
	double boundary[6]{}; // [cx, cy, cz, hx, hy, hz]
};

struct NodePool {
	std::vector<TreeNode> nodes;
	int next_free = 0;

	explicit NodePool(int cap) : nodes(cap) {}
	void clear() { next_free = 0; }
	TreeNode* alloc() {
		if(next_free >= static_cast<int>(nodes.size())) std::abort();
		TreeNode* n = &nodes[next_free++];
		*n = TreeNode{};
		return n;
	}
};

static double rand_double(unsigned int* seed, double lo, double hi) {
	return lo + (static_cast<double>(rand_r(seed)) / RAND_MAX) * (hi - lo);
}

static std::vector<Particle> generate_particles(unsigned int base_seed) {
	std::vector<Particle> p(N_PARTICLES);
	for(int i = 0; i < N_PARTICLES; ++i) {
		unsigned int seed = base_seed + static_cast<unsigned int>(i);
		p[i].base.mass = rand_double(&seed, 0.1, 0.2);
		for(int d = 0; d < 3; ++d) {
			p[i].base.pos[d] = rand_double(&seed, -30.0, 30.0);
			p[i].vel[d] = rand_double(&seed, -3.0, 3.0);
		}
	}
	return p;
}

static int get_octant(const TreeNode* node, const double pos[3]) {
	int o = 0;
	if(pos[0] > node->boundary[0]) o |= 1;
	if(pos[1] > node->boundary[1]) o |= 2;
	if(pos[2] > node->boundary[2]) o |= 4;
	return o;
}

static TreeNode* create_root(Particle* particles, int n, NodePool& pool) {
	double lo[3] = {std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(),
	                std::numeric_limits<double>::infinity()};
	double hi[3] = {-lo[0], -lo[1], -lo[2]};
	for(int i = 0; i < n; ++i) {
		for(int d = 0; d < 3; ++d) {
			lo[d] = std::min(lo[d], particles[i].base.pos[d]);
			hi[d] = std::max(hi[d], particles[i].base.pos[d]);
		}
	}
	TreeNode* root = pool.alloc();
	for(int d = 0; d < 3; ++d) {
		const double half = 0.5 * (hi[d] - lo[d]);
		root->boundary[d + 3] = half > 0.0 ? half : 1.0;
		root->boundary[d] = lo[d] + half;
	}
	return root;
}

static void insert(Particle* p, TreeNode* node, NodePool& pool, int depth);

static void split_node(TreeNode* node, NodePool& pool, int depth) {
	for(int i = 0; i < 8; ++i) {
		TreeNode* c = pool.alloc();
		node->children[i] = c;
		for(int d = 0; d < 3; ++d) {
			c->boundary[d + 3] = node->boundary[d + 3] * 0.5;
			c->boundary[d] = node->boundary[d] + ((i & (1 << d)) ? c->boundary[d + 3] : -c->boundary[d + 3]);
		}
	}
	for(int i = 0; i < node->particle_count; ++i) insert(node->particles[i], node, pool, depth);
	node->particle_count = 0;
}

static void insert(Particle* p, TreeNode* node, NodePool& pool, int depth) {
	if(node->children[0]) {
		insert(p, node->children[get_octant(node, p->base.pos)], pool, depth + 1);
		return;
	}
	if(node->particle_count < LEAF_CAP) {
		node->particles[node->particle_count++] = p;
		return;
	}
	if(depth >= MAX_DEPTH) std::abort();
	split_node(node, pool, depth);
	insert(p, node->children[get_octant(node, p->base.pos)], pool, depth + 1);
}

static void compute_moments(TreeNode* node) {
	node->base = Body{0.0, {0.0, 0.0, 0.0}};
	if(node->children[0]) {
		for(int i = 0; i < 8; ++i) {
			TreeNode* c = node->children[i];
			compute_moments(c);
			node->base.mass += c->base.mass;
			for(int d = 0; d < 3; ++d) node->base.pos[d] += c->base.mass * c->base.pos[d];
		}
	} else {
		for(int i = 0; i < node->particle_count; ++i) {
			Particle* p = node->particles[i];
			node->base.mass += p->base.mass;
			for(int d = 0; d < 3; ++d) node->base.pos[d] += p->base.mass * p->base.pos[d];
		}
	}
	if(node->base.mass == 0.0) return;
	const double inv_m = 1.0 / node->base.mass;
	for(int d = 0; d < 3; ++d) node->base.pos[d] *= inv_m;
}

static void add_acc(double acc[3], const Body& src, const double target_pos[3]) {
	if(src.mass == 0.0) return;
	const double dx = src.pos[0] - target_pos[0];
	const double dy = src.pos[1] - target_pos[1];
	const double dz = src.pos[2] - target_pos[2];
	const double r2 = dx * dx + dy * dy + dz * dz + SOFTENING_SQR;
	const double inv_r = 1.0 / std::sqrt(r2);
	const double f = src.mass * inv_r * inv_r * inv_r;
	acc[0] += f * dx;
	acc[1] += f * dy;
	acc[2] += f * dz;
}

static bool accept_cell(const TreeNode* node, const double target_pos[3]) {
	const double size = 2.0 * std::max({node->boundary[3], node->boundary[4], node->boundary[5]});
	const double dx = node->base.pos[0] - target_pos[0];
	const double dy = node->base.pos[1] - target_pos[1];
	const double dz = node->base.pos[2] - target_pos[2];
	return size * size < THETA * THETA * (dx * dx + dy * dy + dz * dz);
}

static void add_force_tree(TreeNode* node, const Particle& target, double acc[3]) {
	if(node->children[0]) {
		const int octant = get_octant(node, target.base.pos);
		for(int o = 0; o < 8; ++o) {
			if(o == octant) continue;
			TreeNode* c = node->children[o];
			if(c->base.mass == 0.0) continue;
			if(!accept_cell(c, target.base.pos)) add_force_tree(c, target, acc);
			else add_acc(acc, c->base, target.base.pos);
		}
		add_force_tree(node->children[octant], target, acc);
		return;
	}
	for(int i = 0; i < node->particle_count; ++i) {
		if(node->particles[i] != &target) add_acc(acc, node->particles[i]->base, target.base.pos);
	}
}

int main(int argc, char** argv) {
	MPI_Init(&argc, &argv);
	int rank = 0, size = 1;
	MPI_Comm_rank(MPI_COMM_WORLD, &rank);
	MPI_Comm_size(MPI_COMM_WORLD, &size);

	const int n = N_PARTICLES;
	std::vector<Particle> particles = generate_particles(42);

	// Static index ownership: rank r owns particles [displs[r], displs[r] + counts[r]).
	std::vector<int> counts(size), displs(size), byte_counts(size), byte_displs(size);
	int offset = 0;
	for(int r = 0; r < size; ++r) {
		counts[r] = n / size + (r < (n % size) ? 1 : 0);
		displs[r] = offset;
		byte_counts[r] = counts[r] * static_cast<int>(sizeof(Particle));
		byte_displs[r] = offset * static_cast<int>(sizeof(Particle));
		offset += counts[r];
	}

	// --- One-sided MPI setup ---
	// Expose each rank's receive buffer (`recv`) as an RMA window.
	// Every rank writes its own updated slice into every other rank's window at `byte_displs[rank]`.
	std::vector<Particle> recv(n);
	std::vector<Particle> send(counts[rank]);
	MPI_Win win = MPI_WIN_NULL;
	MPI_Win_create(recv.data(), static_cast<MPI_Aint>(n * sizeof(Particle)), 1, MPI_INFO_NULL,
	               MPI_COMM_WORLD, &win);

	NodePool pool(4 * n + 64);
	MPI_Barrier(MPI_COMM_WORLD);
	const double t0 = MPI_Wtime();

	for(int step = 0; step < N_TIMESTEPS; ++step) {
		pool.clear();
		TreeNode* root = create_root(particles.data(), n, pool);
		for(int p = 0; p < n; ++p) insert(&particles[p], root, pool, 0);
		compute_moments(root);

		// Compute forces and integrate only owned particles.
		const int begin = displs[rank];
		const int end = begin + counts[rank];
		for(int p = begin; p < end; ++p) {
			double acc[3] = {0.0, 0.0, 0.0};
			add_force_tree(root, particles[p], acc);
			for(int d = 0; d < 3; ++d) particles[p].vel[d] += acc[d];
		}
		for(int p = begin; p < end; ++p) {
			for(int d = 0; d < 3; ++d) particles[p].base.pos[d] += particles[p].vel[d];
			send[p - begin] = particles[p];
		}

		// --- One-sided MPI communication (active-target fence + MPI_Put) ---
		// 1. Open access/exposure epoch; NOPRECEDE says no prior RMA ops need completion.
		MPI_Win_fence(MPI_MODE_NOPRECEDE, win);
		if(counts[rank] > 0) {
			for(int r = 0; r < size; ++r) {
				if(r == rank) continue;
				// Push our updated slice directly into rank r's `recv` window at `byte_displs[rank]`.
				MPI_Put(send.data(), byte_counts[rank], MPI_BYTE, r, byte_displs[rank],
				        byte_counts[rank], MPI_BYTE, win);
			}
		}
		// 2. Close epoch; guarantees all remote MPI_Puts into our `recv` have landed.
		MPI_Win_fence(MPI_MODE_NOSTORE | MPI_MODE_NOPUT | MPI_MODE_NOSUCCEED, win);

		// Copy remote ranks' updated particles from `recv` back into `particles`.
		for(int r = 0; r < size; ++r) {
			if(r == rank) continue;
			std::copy(recv.begin() + displs[r], recv.begin() + displs[r] + counts[r],
			          particles.begin() + displs[r]);
		}
	}

	MPI_Barrier(MPI_COMM_WORLD);
	const double elapsed = MPI_Wtime() - t0;

	if(rank == 0) {
		double checksum = 0.0;
		for(int p = 0; p < n; ++p) {
			checksum += particles[p].base.pos[0] + 2.0 * particles[p].base.pos[1] +
			            3.0 * particles[p].base.pos[2] + 5.0 * particles[p].vel[0] +
			            7.0 * particles[p].vel[1] + 11.0 * particles[p].vel[2];
		}
		std::printf("n=%d steps=%d ranks=%d time=%.6f checksum=%.17g\n", n, N_TIMESTEPS, size,
		            elapsed, checksum);
	}

	MPI_Win_free(&win);
	MPI_Finalize();
	return 0;
}
