#include "nbody.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

#ifdef COUNT_INTERACTIONS
long long g_interactions = 0;
#endif
#ifdef TREE_ADAPTIVE
Particle* g_interaction_particles = nullptr;
int g_interaction_target = -1;
#endif

TreeNode* NodePool::alloc() {
	if(next_free >= static_cast<int>(nodes.size())) {
		std::fprintf(stderr, "Error: tree node pool capacity exceeded\n");
		std::exit(EXIT_FAILURE);
	}
	TreeNode* node = &nodes[next_free++];
	node->base.mass = 0.0;
	node->base.pos[0] = 0.0;
	node->base.pos[1] = 0.0;
	node->base.pos[2] = 0.0;
	for(int i = 0; i < 8; ++i) node->children[i] = nullptr;
	node->particle_count = 0;
	node->contained = 0;
	node->cost = 0;
	node->depth = 0;
	return node;
}

static double rand_double(unsigned int* seed, double min, double max) {
	return min + (static_cast<double>(rand_r(seed)) / RAND_MAX) * (max - min);
}

std::vector<Particle> generate_particles(unsigned int base_seed) {
	std::vector<Particle> particles(N_PARTICLES);
	for(int i = 0; i < N_PARTICLES; ++i) {
		unsigned int seed = base_seed + static_cast<unsigned int>(i);

		particles[i].base.mass = rand_double(&seed, GENERATING_MIN_MASS, GENERATING_MAX_MASS);

		for(int d = 0; d < 3; ++d) {
#ifdef CORNER
			// Lower 10% corner of the [-30,30]^3 domain.
			const double corner_max =
			    GENERATING_MIN_POS + 0.1 * (GENERATING_MAX_POS - GENERATING_MIN_POS);
			particles[i].base.pos[d] = rand_double(&seed, GENERATING_MIN_POS, corner_max);
#else
			particles[i].base.pos[d] = rand_double(&seed, GENERATING_MIN_POS, GENERATING_MAX_POS);
#endif
#ifdef ZERO_VELOCITY
			particles[i].vel[d] = 0.0;
#else
			particles[i].vel[d] = rand_double(&seed, -GENERATING_MAX_VEL, GENERATING_MAX_VEL);
#endif
		}
#ifdef TREE_ADAPTIVE
		particles[i].interactions = 1; // step 0 fallback: count-based split
#endif
	}
	return particles;
}

void add_acceleration(double acc[3], const Body& source, const double target_pos[3]) {
	if(source.mass == 0.0) return;

	const double dx = source.pos[0] - target_pos[0];
	const double dy = source.pos[1] - target_pos[1];
	const double dz = source.pos[2] - target_pos[2];
	const double r_sqr = dx * dx + dy * dy + dz * dz + SOFTENING_FACTOR * SOFTENING_FACTOR;
	const double inv_r = 1.0 / std::sqrt(r_sqr);
	const double inv_r3 = inv_r * inv_r * inv_r;
	// G = 1: acceleration on the target is m_source * r / |r|^3
	const double f = source.mass * inv_r3;

	acc[0] += f * dx;
	acc[1] += f * dy;
	acc[2] += f * dz;
	COUNT_INTERACTION();
}

void compute_acceleration_direct(const Particle& target, const Particle* particles, int n, double acc[3]) {
	acc[0] = 0.0;
	acc[1] = 0.0;
	acc[2] = 0.0;
	for(int j = 0; j < n; ++j) {
		if(&particles[j] == &target) continue;
		add_acceleration(acc, particles[j].base, target.base.pos);
	}
}
