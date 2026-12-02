#include "nbody.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

int get_octant(const TreeNode* node, const double pos[3]) {
	int octant = 0;
	if(pos[0] > node->boundary[0]) octant |= 1;
	if(pos[1] > node->boundary[1]) octant |= 2;
	if(pos[2] > node->boundary[2]) octant |= 4;
	return octant;
}

TreeNode* create_root(Particle* particles, int n, NodePool& pool) {
	double min_pos[3] = {std::numeric_limits<double>::infinity(),
	                     std::numeric_limits<double>::infinity(),
	                     std::numeric_limits<double>::infinity()};
	double max_pos[3] = {-std::numeric_limits<double>::infinity(),
	                     -std::numeric_limits<double>::infinity(),
	                     -std::numeric_limits<double>::infinity()};

	for(int p = 0; p < n; ++p) {
		for(int d = 0; d < 3; ++d) {
			min_pos[d] = std::min(min_pos[d], particles[p].base.pos[d]);
			max_pos[d] = std::max(max_pos[d], particles[p].base.pos[d]);
		}
	}

	TreeNode* root = pool.alloc();
	for(int d = 0; d < 3; ++d) {
		const double half = 0.5 * (max_pos[d] - min_pos[d]);
		root->boundary[d + 3] = half > 0.0 ? half : 1.0;
		root->boundary[d] = min_pos[d] + 0.5 * (max_pos[d] - min_pos[d]);
	}
	return root;
}

static void split_node(TreeNode* node, NodePool& pool, int depth) {
	for(int i = 0; i < 8; ++i) {
		TreeNode* child = pool.alloc();
		node->children[i] = child;
		child->depth = depth + 1;
		for(int d = 0; d < 3; ++d) {
			child->boundary[d + 3] = node->boundary[d + 3] * 0.5;
			child->boundary[d] =
			    node->boundary[d] + ((i & (1 << d)) ? child->boundary[d + 3] : -child->boundary[d + 3]);
		}
	}
	for(int i = 0; i < node->particle_count; ++i) {
		insert(node->particles[i], node, pool, depth);
	}
	node->particle_count = 0;
}

void insert(Particle* particle, TreeNode* node, NodePool& pool, int depth) {
	if(node->children[0] != nullptr) {
		const int octant = get_octant(node, particle->base.pos);
		insert(particle, node->children[octant], pool, depth + 1);
		return;
	}

	if(node->particle_count < TREE_SPLIT_THRESHOLD) {
		node->particles[node->particle_count++] = particle;
		return;
	}

	if(depth >= MAX_DEPTH) {
		// Only possible for exactly coincident particles; not expected for the
		// continuous initial conditions used here.
		std::fprintf(stderr, "Error: maximum tree depth reached with a full leaf\n");
		std::exit(EXIT_FAILURE);
	}

	split_node(node, pool, depth);
	const int octant = get_octant(node, particle->base.pos);
	insert(particle, node->children[octant], pool, depth + 1);
}

void compute_moments(TreeNode* node) {
	node->base.mass = 0.0;
	node->base.pos[0] = 0.0;
	node->base.pos[1] = 0.0;
	node->base.pos[2] = 0.0;

	if(node->children[0] != nullptr) {
		node->contained = 0;
		node->cost = 0;
		for(int i = 0; i < 8; ++i) {
			TreeNode* child = node->children[i];
			compute_moments(child);
			node->contained += child->contained;
			node->cost += child->cost;
			node->base.mass += child->base.mass;
			for(int d = 0; d < 3; ++d) {
				node->base.pos[d] += child->base.mass * child->base.pos[d];
			}
		}
	} else {
		node->contained = node->particle_count;
		node->cost = static_cast<long long>(node->particle_count) * (node->depth + TREE_COST_BIAS);
		for(int i = 0; i < node->particle_count; ++i) {
			Particle* p = node->particles[i];
			node->base.mass += p->base.mass;
			for(int d = 0; d < 3; ++d) {
				node->base.pos[d] += p->base.mass * p->base.pos[d];
			}
		}
	}

	if(node->base.mass == 0.0) return;
	const double inv_mass = 1.0 / node->base.mass;
	node->base.pos[0] *= inv_mass;
	node->base.pos[1] *= inv_mass;
	node->base.pos[2] *= inv_mass;
}

#ifdef OPENING_CRITERION
static bool accept_cell(const TreeNode* node, const double target_pos[3]) {
	const double size =
	    2.0 * std::max(node->boundary[3], std::max(node->boundary[4], node->boundary[5]));
	const double dx = node->base.pos[0] - target_pos[0];
	const double dy = node->base.pos[1] - target_pos[1];
	const double dz = node->base.pos[2] - target_pos[2];
	const double d_sqr = dx * dx + dy * dy + dz * dz;
	return size * size < THETA * THETA * d_sqr;
}
#endif

#ifdef TREE_ADAPTIVE
void compute_interaction_costs(TreeNode* node, const Particle* base) {
	if(node->children[0] != nullptr) {
		node->cost = 0;
		for(int i = 0; i < 8; ++i) {
			compute_interaction_costs(node->children[i], base);
			node->cost += node->children[i]->cost;
		}
		return;
	}
	node->cost = 0;
	for(int i = 0; i < node->particle_count; ++i) {
		node->cost += base[node->particles[i] - base].interactions;
	}
}
#endif

void add_force_tree(TreeNode* node, const Particle& target, double acc[3]) {
	if(node->children[0] != nullptr) {
		const int octant = get_octant(node, target.base.pos);
		for(int o = 0; o < 8; ++o) {
			if(o == octant) continue;
			TreeNode* child = node->children[o];
			if(child->base.mass == 0.0) continue;
#ifdef OPENING_CRITERION
			if(!accept_cell(child, target.base.pos)) {
				add_force_tree(child, target, acc);
				continue;
			}
#endif
			add_acceleration(acc, child->base, target.base.pos);
		}
		add_force_tree(node->children[octant], target, acc);
		return;
	}

	for(int i = 0; i < node->particle_count; ++i) {
		Particle* p = node->particles[i];
		if(p == &target) continue;
		add_acceleration(acc, p->base, target.base.pos);
	}
}

// Top-down variant: for each child, evaluate the force from its seven siblings
// at the child's centre of mass, add the inherited force, and pass the sum
// down.  A leaf finally adds the exact forces inside the leaf.  This is cheaper
// but less accurate than walking the tree per target particle.
static void push_forces(TreeNode* node, const double inherited[3], const Particle* particles,
                        std::vector<double>& acc) {
	if(node->children[0] != nullptr) {
		for(int c = 0; c < 8; ++c) {
			TreeNode* child = node->children[c];
			if(child->base.mass == 0.0) continue;

			double force[3] = {inherited[0], inherited[1], inherited[2]};
			for(int s = 0; s < 8; ++s) {
				if(s == c) continue;
				TreeNode* sibling = node->children[s];
				if(sibling->base.mass == 0.0) continue;
				add_acceleration(force, sibling->base, child->base.pos);
			}
			push_forces(child, force, particles, acc);
		}
		return;
	}

	for(int i = 0; i < node->particle_count; ++i) {
		Particle* p = node->particles[i];
		double force[3] = {inherited[0], inherited[1], inherited[2]};
		for(int j = 0; j < node->particle_count; ++j) {
			Particle* other = node->particles[j];
			if(other == p) continue;
			add_acceleration(force, other->base, p->base.pos);
		}
		const std::ptrdiff_t index = p - particles;
		acc[3 * index + 0] = force[0];
		acc[3 * index + 1] = force[1];
		acc[3 * index + 2] = force[2];
	}
}

void compute_forces_topdown(TreeNode* root, const Particle* particles, std::vector<double>& acc) {
	const double zero[3] = {0.0, 0.0, 0.0};
	push_forces(root, zero, particles, acc);
}
