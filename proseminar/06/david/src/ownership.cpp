#include "nbody.h"

#include <algorithm>
#include <numeric>
#include <vector>

// Fixed target ownership.  Index split is the balanced baseline; the two slab
// modes assign targets by x position on the fixed simulation domain.
void setup_ownership(const std::vector<Particle>& particles,
                           std::vector<std::vector<int>>& owned, int size) {
	const int n = static_cast<int>(particles.size());
	owned.assign(size, {});

#if defined(BALANCED_SPLIT)
	const int base = n / size;
	const int rem = n % size;
	std::vector<int> order(n);
	std::iota(order.begin(), order.end(), 0);
	std::sort(order.begin(), order.end(), [&](int a, int b) {
		if(particles[a].base.pos[0] != particles[b].base.pos[0]) {
			return particles[a].base.pos[0] < particles[b].base.pos[0];
		}
		return a < b;
	});
	for(int r = 0; r < size; ++r) {
		const int start = r * base + std::min(r, rem);
		const int count = base + (r < rem ? 1 : 0);
		owned[r].assign(order.begin() + start, order.begin() + start + count);
	}
#elif defined(SPATIAL_SPLIT)
	const double lo = GENERATING_MIN_POS;
	const double width = GENERATING_MAX_POS - GENERATING_MIN_POS;
	for(int i = 0; i < n; ++i) {
		int s = static_cast<int>((particles[i].base.pos[0] - lo) / width * size);
		if(s < 0) s = 0;
		if(s >= size) s = size - 1;
		owned[s].push_back(i);
	}
#else
	const int base = n / size;
	const int rem = n % size;
	for(int r = 0; r < size; ++r) {
		const int start = r * base + std::min(r, rem);
		const int count = base + (r < rem ? 1 : 0);
		for(int k = 0; k < count; ++k) owned[r].push_back(start + k);
	}
#endif
}


#ifdef TREE_BALANCE
// Greedy tree-based ownership.  A whole subtree is taken when it fits into the
// current rank's remaining budget; otherwise recurse.  Leaves are split at the
// rank boundary, so counts are exact even when a leaf is larger than a target.
static void collect_subtree(TreeNode* node, int rank, const Particle* base,
                            std::vector<std::vector<int>>& owned) {
	if(node->particle_count > 0) {
		for(int i = 0; i < node->particle_count; ++i) {
			owned[rank].push_back(static_cast<int>(node->particles[i] - base));
		}
		return;
	}
	for(int i = 0; i < 8; ++i) {
		if(node->children[i]) collect_subtree(node->children[i], rank, base, owned);
	}
}

static void assign_subtree(TreeNode* node, const Particle* base, int size,
                           const int* target, int& rank, int& used,
                           std::vector<std::vector<int>>& owned) {
	if(rank >= size || node->contained == 0) return;

	if(node->particle_count > 0) {
		for(int i = 0; i < node->particle_count; ++i) {
			if(used >= target[rank] && rank + 1 < size) {
				++rank;
				used = 0;
			}
			owned[rank].push_back(static_cast<int>(node->particles[i] - base));
			++used;
		}
		return;
	}

	if(used + node->contained <= target[rank]) {
		collect_subtree(node, rank, base, owned);
		used += node->contained;
		return;
	}

	for(int i = 0; i < 8; ++i) {
		if(node->children[i]) {
			assign_subtree(node->children[i], base, size, target, rank, used, owned);
		}
	}
}


#ifdef TREE_COST
static void assign_subtree_cost(TreeNode* node, const Particle* base, int size,
                                const long long* target, int& rank, long long& used,
                                std::vector<std::vector<int>>& owned) {
	if(rank >= size || node->contained == 0) return;

	if(node->particle_count > 0) {
		for(int i = 0; i < node->particle_count; ++i) {
#ifdef TREE_ADAPTIVE
			const long long per_particle = base[node->particles[i] - base].interactions;
#else
			const long long per_particle = node->depth + TREE_COST_BIAS;
#endif
			if(used + per_particle > target[rank] && rank + 1 < size) {
				++rank;
				used = 0;
			}
			owned[rank].push_back(static_cast<int>(node->particles[i] - base));
			used += per_particle;
		}
		return;
	}

	if(used + node->cost <= target[rank]) {
		collect_subtree(node, rank, base, owned);
		used += node->cost;
		return;
	}

	for(int i = 0; i < 8; ++i) {
		if(node->children[i]) {
			assign_subtree_cost(node->children[i], base, size, target, rank, used, owned);
		}
	}
}
#endif

void setup_ownership_tree(TreeNode* root, const Particle* base, int n, int size,
                                 std::vector<std::vector<int>>& owned) {
	(void)n;
	owned.assign(size, {});
#ifdef TREE_COST
	std::vector<long long> target(size);
	const long long per_rank = root->cost / size;
	const long long remainder = root->cost % size;
	for(int r = 0; r < size; ++r) target[r] = per_rank + (r < remainder ? 1 : 0);

	int rank = 0;
	long long used = 0;
	assign_subtree_cost(root, base, size, target.data(), rank, used, owned);
#else
	std::vector<int> target(size);
	const int per_rank = n / size;
	const int remainder = n % size;
	for(int r = 0; r < size; ++r) target[r] = per_rank + (r < remainder ? 1 : 0);

	int rank = 0;
	int used = 0;
	assign_subtree(root, base, size, target.data(), rank, used, owned);
#endif
}
#endif
