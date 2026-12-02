#pragma once

#include <cstddef>
#include <vector>

// ---------------------------------------------------------------------------
// Compile-time configuration.  Override with e.g. -DN_PARTICLES=20000.
// No runtime argument parsing: a binary is one experiment configuration.
// ---------------------------------------------------------------------------
#ifndef N_PARTICLES
#define N_PARTICLES 5000
#endif
#ifndef N_TIMESTEPS
#define N_TIMESTEPS 100
#endif
#ifndef TREE_SPLIT_THRESHOLD
#define TREE_SPLIT_THRESHOLD 32
#endif
#ifndef SOFTENING_FACTOR
#define SOFTENING_FACTOR 0.2
#endif
#ifndef GENERATING_MIN_MASS
#define GENERATING_MIN_MASS 0.1
#endif
#ifndef GENERATING_MAX_MASS
#define GENERATING_MAX_MASS 0.2
#endif
#ifndef GENERATING_MAX_VEL
#define GENERATING_MAX_VEL 3.0
#endif
#ifndef GENERATING_MIN_POS
#define GENERATING_MIN_POS -30.0
#endif
#ifndef GENERATING_MAX_POS
#define GENERATING_MAX_POS 30.0
#endif
#ifndef BASE_SEED
#define BASE_SEED 42
#endif
#ifndef THETA
#define THETA 1.0
#endif
#ifndef MAX_DEPTH
#define MAX_DEPTH 48
#endif

#if defined(DIRECT_SYMMETRIC) && !defined(DIRECT)
#define DIRECT
#endif

#if defined(TOPDOWN) && defined(MPI)
#error "TOPDOWN is sequential only"
#endif
#if defined(TOPDOWN) && defined(DIRECT)
#error "TOPDOWN and DIRECT are mutually exclusive"
#endif
#if defined(TREE_BALANCE) && !defined(MPI)
#error "TREE_BALANCE is an MPI-only load-balancing mode"
#endif
#ifndef TREE_COST_BIAS
#define TREE_COST_BIAS 1
#endif
#if TREE_COST_BIAS < 0
#error "TREE_COST_BIAS must be non-negative"
#endif
#if defined(TREE_COST) && !defined(TREE_BALANCE)
#error "TREE_COST requires TREE_BALANCE"
#endif
#if defined(TREE_ADAPTIVE) && !defined(TREE_BALANCE)
#error "TREE_ADAPTIVE requires TREE_BALANCE"
#endif
#if defined(TREE_ADAPTIVE) && !defined(TREE_COST)
#error "TREE_ADAPTIVE requires TREE_COST"
#endif
#if defined(TREE_ADAPTIVE) && !defined(COUNT_INTERACTIONS)
#error "TREE_ADAPTIVE requires COUNT_INTERACTIONS"
#endif

struct Particle;

// Optional cheap interaction counter.  Counting is compiled out for timing
// runs; a separate -DCOUNT_INTERACTIONS build reports the work.
#ifdef COUNT_INTERACTIONS
extern long long g_interactions;
#ifdef TREE_ADAPTIVE
extern Particle* g_interaction_particles;
extern int g_interaction_target;
#define COUNT_INTERACTION() \
	(++g_interactions, (g_interaction_target >= 0 ? ++g_interaction_particles[g_interaction_target].interactions : 0))
#else
#define COUNT_INTERACTION() (++g_interactions)
#endif
#else
#define COUNT_INTERACTION() ((void)0)
#endif

struct Body {
	double mass;
	double pos[3];
};

struct Particle {
	Body base;
	double vel[3];
#ifdef TREE_ADAPTIVE
	long long interactions; // previous-step count, used as the tree cost
#endif
};

struct TreeNode {
	Body base; // mass and centre of mass
	TreeNode* children[8];
	Particle* particles[TREE_SPLIT_THRESHOLD];
	int particle_count;
	int contained; // particles in this subtree (leaves: particle_count)
	long long cost; // sum of (leaf depth + 1) over particles in this subtree
	int depth;
	double boundary[6]; // [x_center, y_center, z_center, x_half, y_half, z_half]
};

struct NodePool {
	std::vector<TreeNode> nodes;
	int next_free;

	explicit NodePool(int capacity) : nodes(static_cast<std::size_t>(capacity)), next_free(0) {}
	void clear() { next_free = 0; }
	TreeNode* alloc();
};

std::vector<Particle> generate_particles(unsigned int base_seed);

int get_octant(const TreeNode* node, const double pos[3]);
TreeNode* create_root(Particle* particles, int n, NodePool& pool);
void insert(Particle* particle, TreeNode* node, NodePool& pool, int depth);
void compute_moments(TreeNode* node);
#ifdef TREE_ADAPTIVE
void compute_interaction_costs(TreeNode* node, const Particle* base);
#endif

void add_acceleration(double acc[3], const Body& source, const double target_pos[3]);
void add_force_tree(TreeNode* node, const Particle& target, double acc[3]);
void compute_forces_topdown(TreeNode* root, const Particle* particles, std::vector<double>& acc);

void setup_ownership(const std::vector<Particle>& particles,
                     std::vector<std::vector<int>>& owned, int size);
#ifdef TREE_BALANCE
void setup_ownership_tree(TreeNode* root, const Particle* base, int n, int size,
                          std::vector<std::vector<int>>& owned);
#endif

void compute_acceleration_direct(const Particle& target, const Particle* particles, int n, double acc[3]);
