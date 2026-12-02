#include "nbody.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numeric>
#include <vector>

#ifdef MPI
#include <mpi.h>
#endif

#if defined(VALIDATE) && defined(MPI)
#error "VALIDATE is a sequential check"
#endif
#if defined(VALIDATE) && defined(DIRECT)
#error "VALIDATE compares the tree against direct forces"
#endif

static double now() {
#ifdef MPI
	return MPI_Wtime();
#else
	using clock = std::chrono::steady_clock;
	return std::chrono::duration<double>(clock::now().time_since_epoch()).count();
#endif
}

static const char* variant_name() {
#ifdef DIRECT_SYMMETRIC
	return "direct_sym";
#elif defined(DIRECT)
	return "direct";
#elif defined(TOPDOWN)
	return "topdown";
#elif defined(OPENING_CRITERION)
	return "bh";
#else
	return "bh_nocrit";
#endif
}

static const char* split_name() {
#ifdef DIRECT_SYMMETRIC
	return "pairs";
#elif defined(TREE_BALANCE)
	return "tree";
#elif defined(BALANCED_SPLIT)
	return "slab_balanced";
#elif defined(SPATIAL_SPLIT)
	return "slab";
#else
	return "index";
#endif
}

static const char* dist_name() {
#ifdef CORNER
	return "corner";
#else
	return "uniform";
#endif
}

static const char* vel_name() {
#ifdef ZERO_VELOCITY
	return "zero";
#else
	return "normal";
#endif
}

int main(int argc, char** argv) {
	int rank = 0;
	int size = 1;
#ifdef MPI
	MPI_Init(&argc, &argv);
	MPI_Comm_rank(MPI_COMM_WORLD, &rank);
	MPI_Comm_size(MPI_COMM_WORLD, &size);
#else
	(void)argc;
	(void)argv;
#endif

#ifdef OPENING_CRITERION
	char theta_buf[32];
	std::snprintf(theta_buf, sizeof(theta_buf), "%.4g", static_cast<double>(THETA));
	const char* theta_str = theta_buf;
#else
	const char* theta_str = "off";
#endif

	std::vector<Particle> particles = generate_particles(BASE_SEED);
	const int n = N_PARTICLES;

#ifdef VALIDATE
	{
	std::vector<double> acc_direct(3 * n, 0.0);
	std::vector<double> acc_tree(3 * n, 0.0);
	for(int p = 0; p < n; ++p) {
		compute_acceleration_direct(particles[p], particles.data(), n, &acc_direct[3 * p]);
	}

#ifdef COUNT_INTERACTIONS
	g_interactions = 0;
#endif
	NodePool vpool(4 * n + 64);
	TreeNode* vroot = create_root(particles.data(), n, vpool);
	for(int p = 0; p < n; ++p) insert(&particles[p], vroot, vpool, 0);
	compute_moments(vroot);
#ifdef TOPDOWN
	compute_forces_topdown(vroot, particles.data(), acc_tree);
#else
	for(int p = 0; p < n; ++p) add_force_tree(vroot, particles[p], &acc_tree[3 * p]);
#endif

	double num = 0.0;
	double den = 0.0;
	double max_rel = 0.0;
	for(int p = 0; p < n; ++p) {
		double diff_sqr = 0.0;
		double ref_sqr = 0.0;
		for(int d = 0; d < 3; ++d) {
			const double diff = acc_tree[3 * p + d] - acc_direct[3 * p + d];
			diff_sqr += diff * diff;
			ref_sqr += acc_direct[3 * p + d] * acc_direct[3 * p + d];
		}
		num += diff_sqr;
		den += ref_sqr;
		if(ref_sqr > 0.0) max_rel = std::max(max_rel, std::sqrt(diff_sqr / ref_sqr));
	}
	const double l2_rel = std::sqrt(num / den);
#ifdef COUNT_INTERACTIONS
	const long long inter_total = g_interactions;
	const double inter_pp = static_cast<double>(inter_total) / n;
#else
	const long long inter_total = -1;
	const double inter_pp = -1.0;
#endif
	std::printf(
	    "VALIDATE variant=%s theta=%s n=%d l2_rel=%.6f max_rel=%.6f inter_total=%lld inter_pp=%.3f\n",
	    variant_name(), theta_str, n, l2_rel, max_rel, inter_total, inter_pp);
	return 0;
	}
#endif

	std::vector<std::vector<int>> owned;
	setup_ownership(particles, owned, size);

#ifdef MPI
	std::vector<int> counts(size);
	std::vector<int> displs(size);
	std::vector<int> byte_counts(size);
	std::vector<int> byte_displs(size);
	int offset = 0;
	for(int r = 0; r < size; ++r) {
		counts[r] = static_cast<int>(owned[r].size());
		displs[r] = offset;
		byte_counts[r] = counts[r] * static_cast<int>(sizeof(Particle));
		byte_displs[r] = offset * static_cast<int>(sizeof(Particle));
		offset += counts[r];
	}
	if(offset != n) {
		std::fprintf(stderr, "Error: ownership does not cover all particles\n");
		MPI_Abort(MPI_COMM_WORLD, EXIT_FAILURE);
	}
	std::vector<Particle> recv(n);
	std::vector<Particle> send;
	Particle dummy{};
	(void)dummy;
#endif

	NodePool pool(4 * n + 64);
	double t_build = 0.0;
	double t_force = 0.0;
	double t_comm = 0.0;
#ifdef COUNT_INTERACTIONS
	g_interactions = 0;
#endif
#ifdef TOPDOWN
	std::vector<double> topdown_acc(3 * n, 0.0);
#endif
#ifdef DIRECT_SYMMETRIC
	std::vector<double> direct_acc(3 * n, 0.0);
#endif

#ifdef MPI
	MPI_Barrier(MPI_COMM_WORLD);
#endif
	const double t_start = now();

	for(int step = 0; step < N_TIMESTEPS; ++step) {
#ifndef DIRECT
		const double tb0 = now();
		pool.clear();
		TreeNode* root = create_root(particles.data(), n, pool);
		for(int p = 0; p < n; ++p) insert(&particles[p], root, pool, 0);
		compute_moments(root);
#ifdef TREE_ADAPTIVE
		compute_interaction_costs(root, particles.data());
		g_interaction_particles = particles.data();
#endif
#ifdef TREE_BALANCE
		setup_ownership_tree(root, particles.data(), n, size, owned);
		int tree_offset = 0;
		for(int r = 0; r < size; ++r) {
			counts[r] = static_cast<int>(owned[r].size());
			displs[r] = tree_offset;
			byte_counts[r] = counts[r] * static_cast<int>(sizeof(Particle));
			byte_displs[r] = tree_offset * static_cast<int>(sizeof(Particle));
			tree_offset += counts[r];
		}
		if(tree_offset != n) {
			std::fprintf(stderr, "Error: tree ownership does not cover all particles\n");
			MPI_Abort(MPI_COMM_WORLD, EXIT_FAILURE);
		}
#endif
		t_build += now() - tb0;
#endif

		const double tf0 = now();
#ifdef TOPDOWN
		compute_forces_topdown(root, particles.data(), topdown_acc);
		for(int p = 0; p < n; ++p) {
			for(int d = 0; d < 3; ++d) particles[p].vel[d] += topdown_acc[3 * p + d];
		}
		for(int p = 0; p < n; ++p) {
			for(int d = 0; d < 3; ++d) particles[p].base.pos[d] += particles[p].vel[d];
		}
		t_force += now() - tf0;
#elif defined(DIRECT_SYMMETRIC)
		// Pair split: every unordered pair is evaluated once.  In MPI the
		// endpoints live on different ranks, so allreduce the partial
		// accelerations.  All ranks then apply the same update and stay in
		// sync, which means no allgather is needed for this variant.
		std::fill(direct_acc.begin(), direct_acc.end(), 0.0);
		for(int i = rank; i < n; i += size) {
			for(int j = i + 1; j < n; ++j) {
				const double dx = particles[j].base.pos[0] - particles[i].base.pos[0];
				const double dy = particles[j].base.pos[1] - particles[i].base.pos[1];
				const double dz = particles[j].base.pos[2] - particles[i].base.pos[2];
				const double r_sqr = dx * dx + dy * dy + dz * dz + SOFTENING_FACTOR * SOFTENING_FACTOR;
				const double inv_r = 1.0 / std::sqrt(r_sqr);
				const double inv_r3 = inv_r * inv_r * inv_r;
				const double f_i = particles[j].base.mass * inv_r3;
				const double f_j = particles[i].base.mass * inv_r3;

				direct_acc[3 * i + 0] += f_i * dx;
				direct_acc[3 * i + 1] += f_i * dy;
				direct_acc[3 * i + 2] += f_i * dz;
				direct_acc[3 * j + 0] -= f_j * dx;
				direct_acc[3 * j + 1] -= f_j * dy;
				direct_acc[3 * j + 2] -= f_j * dz;
				COUNT_INTERACTION();
			}
		}
		t_force += now() - tf0;

		const double tc0 = now();
#ifdef MPI
		MPI_Allreduce(MPI_IN_PLACE, direct_acc.data(), 3 * n, MPI_DOUBLE, MPI_SUM, MPI_COMM_WORLD);
#endif
		t_comm += now() - tc0;

		for(int p = 0; p < n; ++p) {
			for(int d = 0; d < 3; ++d) particles[p].vel[d] += direct_acc[3 * p + d];
		}
		for(int p = 0; p < n; ++p) {
			for(int d = 0; d < 3; ++d) particles[p].base.pos[d] += particles[p].vel[d];
		}
#else
		for(int p : owned[rank]) {
			double acc[3] = {0.0, 0.0, 0.0};
#ifdef DIRECT
			compute_acceleration_direct(particles[p], particles.data(), n, acc);
#else
#ifdef TREE_ADAPTIVE
			particles[p].interactions = 0;
			g_interaction_target = p;
#endif
			add_force_tree(root, particles[p], acc);
#ifdef TREE_ADAPTIVE
			g_interaction_target = -1;
#endif
#endif
			for(int d = 0; d < 3; ++d) particles[p].vel[d] += acc[d];
		}
		for(int p : owned[rank]) {
			for(int d = 0; d < 3; ++d) particles[p].base.pos[d] += particles[p].vel[d];
		}
		t_force += now() - tf0;
#endif

#if defined(MPI) && !defined(DIRECT_SYMMETRIC)
		const double tc0 = now();
		send.resize(counts[rank]);
		for(int k = 0; k < counts[rank]; ++k) send[k] = particles[owned[rank][k]];
		MPI_Allgatherv(send.empty() ? &dummy : send.data(), byte_counts[rank], MPI_BYTE, recv.data(),
		               byte_counts.data(), byte_displs.data(), MPI_BYTE, MPI_COMM_WORLD);
		for(int r = 0; r < size; ++r) {
			for(int k = 0; k < counts[r]; ++k) {
				particles[owned[r][k]] = recv[displs[r] + k];
			}
		}
		t_comm += now() - tc0;
#endif
	}

#ifdef MPI
	MPI_Barrier(MPI_COMM_WORLD);
#endif
	const double total = now() - t_start;

#ifdef CHECKSUM
	if(rank == 0) {
		double checksum = 0.0;
		for(int p = 0; p < n; ++p) {
			checksum += particles[p].base.pos[0] + 2.0 * particles[p].base.pos[1] +
			            3.0 * particles[p].base.pos[2] + 5.0 * particles[p].vel[0] +
			            7.0 * particles[p].vel[1] + 11.0 * particles[p].vel[2];
		}
		std::fprintf(stderr, "CHECKSUM %.17g\n", checksum);
	}
#endif

	double force_max = t_force;
	double force_min = t_force;
	double force_avg = t_force;
#ifdef MPI
	MPI_Reduce(&t_force, &force_max, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
	MPI_Reduce(&t_force, &force_min, 1, MPI_DOUBLE, MPI_MIN, 0, MPI_COMM_WORLD);
	MPI_Reduce(&t_force, &force_avg, 1, MPI_DOUBLE, MPI_SUM, 0, MPI_COMM_WORLD);
	force_avg /= size;
#endif

	long long inter_total = -1;
	long long inter_max = -1;
	double inter_pp = -1.0;
#ifdef COUNT_INTERACTIONS
#ifdef MPI
	MPI_Reduce(&g_interactions, &inter_total, 1, MPI_LONG_LONG, MPI_SUM, 0, MPI_COMM_WORLD);
	MPI_Reduce(&g_interactions, &inter_max, 1, MPI_LONG_LONG, MPI_MAX, 0, MPI_COMM_WORLD);
#else
	inter_total = g_interactions;
	inter_max = g_interactions;
#endif
	inter_pp = static_cast<double>(inter_total) / (static_cast<double>(n) * N_TIMESTEPS);
#endif

	if(rank == 0) {
		std::printf(
		    "BENCH variant=%s split=%s dist=%s vel=%s theta=%s n=%d steps=%d ranks=%d "
		    "total=%.6f build=%.6f force=%.6f comm=%.6f "
		    "force_max=%.6f force_avg=%.6f force_min=%.6f "
		    "inter_total=%lld inter_max=%lld inter_pp=%.3f\n",
		    variant_name(), split_name(), dist_name(), vel_name(), theta_str, n, N_TIMESTEPS, size,
		    total, t_build, t_force, t_comm, force_max, force_avg, force_min, inter_total, inter_max,
		    inter_pp);
	}

#ifdef MPI
	MPI_Finalize();
#endif
	return 0;
}
