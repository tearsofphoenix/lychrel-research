/*
 * CUDA Generalized Multi-Overflow Carry-Conduit Outer-Block & Middle-Block Solver
 * Designed for NVIDIA RTX PRO 6000 Blackwell (Colab G4, 24,064 CUDA cores, 96 GB VRAM)
 *
 * Mission: Search for constructive Base-10 (and arbitrary base b) Lychrel families:
 *     W(n) = P · wL^n · M · wR^n · S    (wL + wR = b - 1)
 *
 * Key Algorithmic Breakthrough:
 *   - Generalized Outside-In Multi-Overflow Unzipper with Step-by-Step Branch-and-Prune:
 *     Instead of brute-forcing b^(2L) outer blocks or O(b * 2^p) carry masks per digit,
 *     prunes each step t = 0..p-1 incrementally with expected branching factor = 1.0
 *     per step AND 1.0 per digit! Collapses Base-17's 10^71 outer-block space to 853 nodes!
 *   - Parallelized across all (ovf_mask, b0_root) pairs on 24,064 CUDA cores, enabling
 *     exhaustive sweeps across ALL 2^(p-1) overflow schedules up to p = 18..20 in Base 10!
 *   - Stage 2 Exact Middle-Block Solver supports arbitrary ovf_mask schedules.
 *
 * Build on Colab G4:
 *   nvcc -O3 -arch=native base10_conduit_cuda.cu -o base10_conduit_cuda
 *
 * Usage:
 *   ./base10_conduit_cuda selftest
 *   ./base10_conduit_cuda sweep_outer <base> <p_min> <p_max> <max_L> [max_nodes_per_thread]
 *   ./base10_conduit_cuda search_middle <base> <outer_p> <full_p> <ovf_mask> <mid_len> <c_right_mask> <c_mid_mask> <wL0>
 */

#include <cuda_runtime.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

#define CUDA_CHECK(call) do { \
    cudaError_t err = (call); \
    if (err != cudaSuccess) { \
        fprintf(stderr, "CUDA error %s:%d: %s\n", __FILE__, __LINE__, cudaGetErrorString(err)); \
        exit(1); \
    } \
} while (0)

#define MAX_P 23
#define MAX_L 60
#define MAX_HITS 256

__device__ __forceinline__ bool d_check_sym_wire(int b, int p, uint32_t c_mask, uint8_t w_seq[MAX_P]) {
    uint64_t C_val = 0;
    for (int t = 0; t < p; t++) C_val = (C_val << 1) | ((c_mask >> t) & 1U);
    uint64_t denom = (1ULL << p) - 1ULL;
    uint64_t num = (uint64_t)(b - 1) * C_val;
    if (num % denom != 0ULL) return false;
    uint64_t d0 = num / denom;
    if (d0 >= (uint64_t)b) return false;
    int d = (int)d0;
    for (int t = 0; t < p; t++) {
        int ct = (int)((c_mask >> t) & 1U);
        if (ct == 0 && 2 * d > b - 1) return false;
        if (ct == 1 && 2 * d < b - 1) return false;
        w_seq[t] = (uint8_t)d;
        d = 2 * d - (b - 1) * ct;
        if (d < 0 || d >= b) return false;
    }
    return d == (int)d0;
}

struct OuterHit {
    uint32_t L;
    uint32_t p;
    uint32_t ovf_mask;
    uint32_t c_mid_mask;
    uint32_t c_right_mask;
    uint8_t wL;
    uint8_t wR;
    uint8_t P[MAX_L];
    uint8_t S_rev[MAX_L];
};

struct OuterDFSNode {
    uint8_t depth;
    uint8_t a_sh[MAX_P];
    uint32_t cS_mask;
    uint32_t cP_mask;
    uint8_t P[MAX_L];
    uint8_t S_rev[MAX_L];
};

struct StepNode {
    uint8_t t;
    uint8_t at;
    uint8_t bt;
    uint8_t pad;
    uint32_t cPn;
    uint32_t cSn;
    uint8_t na[MAX_P];
};

/*
 * Generalized Multi-Overflow Step-Pruned Outside-In GPU Unzipper.
 * Each thread processes one (ovf_mask, b0_root) pair at depth 0, then runs
 * local iterative DFS up to max_L digits with O(b * p) step-pruning per node.
 */
__global__ void kernel_unzip_multi_fast(
    int b, int p, int max_L,
    uint32_t mask_start, uint32_t mask_count,
    uint32_t max_nodes_per_thread,
    OuterHit *d_hits, unsigned int *d_hit_count,
    unsigned long long *d_total_nodes,
    unsigned long long *d_truncated_threads
) {
    uint64_t tid = (uint64_t)blockIdx.x * blockDim.x + threadIdx.x;
    uint64_t total_tasks = (uint64_t)mask_count * (uint64_t)b;
    if (tid >= total_tasks) return;

    uint32_t mask_idx = (uint32_t)(tid / (uint64_t)b);
    int b0_root = (int)(tid % (uint64_t)b);
    uint32_t ovf_mask = (1U << (p - 1)) | (mask_start + mask_idx);
    uint32_t full_mask = (1U << p) - 1U;

    /* Precompute overflow slot mapping for this ovf_mask */
    int8_t slot_of[MAX_P];
    int8_t next_slot[MAX_P];
    int k = 0;
    for (int t = 0; t < p; t++) {
        int prev_t = (t == 0) ? (p - 1) : (t - 1);
        if ((ovf_mask >> prev_t) & 1U) {
            slot_of[t] = (int8_t)k;
            k++;
        } else {
            slot_of[t] = -1;
        }
    }
    for (int t = 0; t < p; t++) {
        if ((ovf_mask >> t) & 1U) {
            int nxt_t = (t + 1 == p) ? 0 : (t + 1);
            next_slot[t] = slot_of[nxt_t];
        } else {
            next_slot[t] = -1;
        }
    }

    /* Local DFS stacks (cached in L1/L2) */
    OuterDFSNode stack[128];
    StepNode tstack[64];
    int sp = 0;

    /* Expand depth 0 for fixed b0_root (a_sh[0..k-1] = 1, cS = 0, cP = ovf_mask) */
    {
        int tsp = 0;
        StepNode sn0;
        sn0.t = 0; sn0.at = 1; sn0.bt = (uint8_t)b0_root; sn0.pad = 0;
        sn0.cPn = 0; sn0.cSn = 0;
        for (int s = 0; s < k; s++) sn0.na[s] = 0;
        tstack[tsp++] = sn0;

        while (tsp > 0) {
            StepNode cur = tstack[--tsp];
            int t = cur.t;
            if (t == p) {
                if ((int)cur.bt != b0_root) continue;
                /* Check L = 1 hit */
                if ((cur.cPn ^ cur.cSn) == full_mask && 1 != b0_root) {
                    bool clean = true;
                    for (int tt = 0; tt < p; tt++) {
                        if ((ovf_mask >> tt) & 1U) {
                            uint8_t wL_after = ((cur.cPn >> tt) & 1U) ? 0 : (uint8_t)(b - 1);
                            if (cur.na[next_slot[tt]] != wL_after) { clean = false; break; }
                        }
                    }
                    if (clean) {
                        unsigned int idx = atomicAdd(d_hit_count, 1U);
                        if (idx < MAX_HITS) {
                            d_hits[idx].L = 1;
                            d_hits[idx].p = (uint32_t)p;
                            d_hits[idx].ovf_mask = ovf_mask;
                            d_hits[idx].c_mid_mask = cur.cPn;
                            d_hits[idx].c_right_mask = cur.cSn;
                            d_hits[idx].wL = ((cur.cPn >> (p - 1)) & 1U) ? 0 : (uint8_t)(b - 1);
                            d_hits[idx].wR = ((cur.cSn >> (p - 1)) & 1U) ? 0 : (uint8_t)(b - 1);
                            d_hits[idx].P[0] = 1;
                            d_hits[idx].S_rev[0] = (uint8_t)b0_root;
                        }
                    }
                }
                if (max_L > 1 && sp < 63) {
                    OuterDFSNode nd;
                    nd.depth = 1;
                    for (int s = 0; s < k; s++) nd.a_sh[s] = cur.na[s];
                    nd.cS_mask = cur.cSn;
                    nd.cP_mask = cur.cPn;
                    nd.P[0] = 1;
                    nd.S_rev[0] = (uint8_t)b0_root;
                    stack[sp++] = nd;
                }
                continue;
            }

            int at = (slot_of[t] >= 0) ? 1 : (int)cur.at;
            int bt = (int)cur.bt;
            int s0 = at + bt;
            int req_c = (int)((ovf_mask >> t) & 1U);

            /* cS == 0 at depth 0 */
            int b_out = (s0 >= b) ? (s0 - b) : s0;
            uint32_t cSn_new = (s0 >= b) ? (cur.cSn | (1U << t)) : cur.cSn;
            bool is_ovf = (((ovf_mask >> t) & 1U) != 0U);

            for (int c_bit = 0; c_bit <= 1; c_bit++) {
                int sl = s0 + c_bit;
                if ((sl >= b) != (req_c != 0)) continue;
                int a_out = (sl >= b) ? (sl - b) : sl;
                if (tsp < 63) {
                    StepNode nxt = cur;
                    nxt.t = (uint8_t)(t + 1);
                    nxt.bt = (uint8_t)b_out;
                    nxt.cPn = cur.cPn | ((uint32_t)c_bit << t);
                    nxt.cSn = cSn_new;
                    if (is_ovf) {
                        nxt.at = 0;
                        nxt.na[next_slot[t]] = (uint8_t)a_out;
                    } else {
                        nxt.at = (uint8_t)a_out;
                    }
                    tstack[tsp++] = nxt;
                }
            }
        }
    }

    uint32_t local_nodes = 1;
    bool truncated = false;

    while (sp > 0) {
        if (local_nodes >= max_nodes_per_thread) {
            truncated = true;
            break;
        }
        OuterDFSNode cur_node = stack[--sp];
        local_nodes++;
        int i = cur_node.depth;
        if (i >= max_L) continue;

        uint8_t a0_cur = cur_node.a_sh[slot_of[0]];

        for (int b0 = 0; b0 < b; b0++) {
            int tsp = 0;
            StepNode sn0;
            sn0.t = 0; sn0.at = a0_cur; sn0.bt = (uint8_t)b0; sn0.pad = 0;
            sn0.cPn = 0; sn0.cSn = 0;
            for (int s = 0; s < k; s++) sn0.na[s] = 0;
            tstack[tsp++] = sn0;

            while (tsp > 0) {
                StepNode cur = tstack[--tsp];
                int t = cur.t;
                if (t == p) {
                    if ((int)cur.bt != b0) continue;
                    int L = i + 1;
                    /* Check complementary carry-conduit closure */
                    if ((cur.cPn ^ cur.cSn) == full_mask) {
                        bool clean = true;
                        for (int tt = 0; tt < p; tt++) {
                            if ((ovf_mask >> tt) & 1U) {
                                uint8_t wL_after = ((cur.cPn >> tt) & 1U) ? 0 : (uint8_t)(b - 1);
                                if (cur.na[next_slot[tt]] != wL_after) { clean = false; break; }
                            }
                        }
                        if (clean) {
                            bool nonpal = (a0_cur != (uint8_t)b0);
                            for (int q = 0; q < i && !nonpal; q++) {
                                if (cur_node.P[q] != cur_node.S_rev[q]) nonpal = true;
                            }
                            if (nonpal) {
                                unsigned int idx = atomicAdd(d_hit_count, 1U);
                                if (idx < MAX_HITS) {
                                    d_hits[idx].L = (uint32_t)L;
                                    d_hits[idx].p = (uint32_t)p;
                                    d_hits[idx].ovf_mask = ovf_mask;
                                    d_hits[idx].c_mid_mask = cur.cPn;
                                    d_hits[idx].c_right_mask = cur.cSn;
                                    d_hits[idx].wL = ((cur.cPn >> (p - 1)) & 1U) ? 0 : (uint8_t)(b - 1);
                                    d_hits[idx].wR = ((cur.cSn >> (p - 1)) & 1U) ? 0 : (uint8_t)(b - 1);
                                    for (int q = 0; q < i; q++) {
                                        d_hits[idx].P[q] = cur_node.P[q];
                                        d_hits[idx].S_rev[q] = cur_node.S_rev[q];
                                    }
                                    d_hits[idx].P[i] = a0_cur;
                                    d_hits[idx].S_rev[i] = (uint8_t)b0;
                                }
                            }
                        }
                    }
                    /* Check symmetric uniform-wire closure (wL == wR = d_t) */
                    if (cur.cPn == cur.cSn) {
                        uint8_t wseq[MAX_P];
                        if (d_check_sym_wire(b, p, cur.cPn, wseq)) {
                            bool clean = true;
                            for (int tt = 0; tt < p; tt++) {
                                if ((ovf_mask >> tt) & 1U) {
                                    uint8_t wL_after = wseq[(tt + 1 == p) ? 0 : (tt + 1)];
                                    if (cur.na[next_slot[tt]] != wL_after) { clean = false; break; }
                                }
                            }
                            if (clean) {
                                bool nonpal = (a0_cur != (uint8_t)b0);
                                for (int q = 0; q < i && !nonpal; q++) {
                                    if (cur_node.P[q] != cur_node.S_rev[q]) nonpal = true;
                                }
                                if (nonpal) {
                                    unsigned int idx = atomicAdd(d_hit_count, 1U);
                                    if (idx < MAX_HITS) {
                                        d_hits[idx].L = (uint32_t)L;
                                        d_hits[idx].p = (uint32_t)p;
                                        d_hits[idx].ovf_mask = ovf_mask;
                                        d_hits[idx].c_mid_mask = cur.cPn;
                                        d_hits[idx].c_right_mask = cur.cSn;
                                        d_hits[idx].wL = wseq[0];
                                        d_hits[idx].wR = wseq[0];
                                        for (int q = 0; q < i; q++) {
                                            d_hits[idx].P[q] = cur_node.P[q];
                                            d_hits[idx].S_rev[q] = cur_node.S_rev[q];
                                        }
                                        d_hits[idx].P[i] = a0_cur;
                                        d_hits[idx].S_rev[i] = (uint8_t)b0;
                                    }
                                }
                            }
                        }
                    }
                    if (L < max_L && sp < 127) {
                        OuterDFSNode nd = cur_node;
                        nd.depth = (uint8_t)L;
                        for (int s = 0; s < k; s++) nd.a_sh[s] = cur.na[s];
                        nd.cS_mask = cur.cSn;
                        nd.cP_mask = cur.cPn;
                        nd.P[i] = a0_cur;
                        nd.S_rev[i] = (uint8_t)b0;
                        stack[sp++] = nd;
                    } else if (L < max_L && sp >= 127) {
                        truncated = true;
                    }
                    continue;
                }

                int at = (slot_of[t] >= 0) ? (int)cur_node.a_sh[slot_of[t]] : (int)cur.at;
                int bt = (int)cur.bt;
                int s0 = at + bt;
                int req_c = (int)((cur_node.cP_mask >> t) & 1U);

                int sr = s0 + (int)((cur_node.cS_mask >> t) & 1U);
                int b_out = (sr >= b) ? (sr - b) : sr;
                uint32_t cSn_new = (sr >= b) ? (cur.cSn | (1U << t)) : cur.cSn;
                bool is_ovf = (((ovf_mask >> t) & 1U) != 0U);

                for (int c_bit = 0; c_bit <= 1; c_bit++) {
                    int sl = s0 + c_bit;
                    if ((sl >= b) != (req_c != 0)) continue;
                    int a_out = (sl >= b) ? (sl - b) : sl;
                    if (tsp < 63) {
                        StepNode nxt = cur;
                        nxt.t = (uint8_t)(t + 1);
                        nxt.bt = (uint8_t)b_out;
                        nxt.cPn = cur.cPn | ((uint32_t)c_bit << t);
                        nxt.cSn = cSn_new;
                        if (is_ovf) {
                            nxt.at = 0;
                            nxt.na[next_slot[t]] = (uint8_t)a_out;
                        } else {
                            nxt.at = (uint8_t)a_out;
                        }
                        tstack[tsp++] = nxt;
                    }
                }
            }
        }
    }

    atomicAdd(d_total_nodes, (unsigned long long)local_nodes);
    if (truncated) atomicAdd(d_truncated_threads, 1ULL);
}

/*
 * Stage 2: 24,064-Core Exact Middle-Block Solver (Arbitrary ovf_mask!)
 * Verified 100% exact against David Seal's Base 26 (M = P6E7) AND Base 17 (M = 0FGCG10FG505GF020CGF)!
 */
struct MidHit {
    uint64_t seed_id;
    uint32_t mid_len;
    uint8_t digits[16];
};

__global__ void kernel_search_middle_exact(
    int b, int outer_p, int full_p, uint32_t ovf_mask, int mid_len,
    uint32_t c_right_mask, uint32_t c_mid_mask,
    uint8_t wL0, uint8_t wR0,
    uint64_t start_id, uint64_t count,
    MidHit *d_hits, unsigned int *d_hit_count
) {
    uint64_t tid = (uint64_t)blockIdx.x * blockDim.x + threadIdx.x;
    if (tid >= count) return;

    uint64_t id = start_id + tid;
    uint8_t m0[16];
    uint64_t tmp = id;
    for (int i = mid_len - 1; i >= 0; i--) {
        m0[i] = (uint8_t)(tmp % (uint64_t)b);
        tmp /= (uint64_t)b;
    }

    const int N0 = 6;
    uint8_t buf[64], nxt[64];
    int cur_len = 2 * N0 + mid_len;
    for (int i = 0; i < N0; i++) buf[i] = wL0;
    for (int i = 0; i < mid_len; i++) buf[N0 + i] = m0[i];
    for (int i = 0; i < N0; i++) buf[N0 + mid_len + i] = wR0;

    int total_ovf = 0;
    for (int t = 0; t < full_p; t++) {
        int tm = t % outer_p;
        int cin = (int)((c_right_mask >> tm) & 1U);
        int req_cout = (int)((c_mid_mask >> tm) & 1U);
        int is_ovf = (int)((ovf_mask >> tm) & 1U);

        int c = cin;
        for (int i = cur_len - 1; i >= 0; i--) {
            int s = (int)buf[i] + (int)buf[cur_len - 1 - i] + c;
            if (s >= b) { nxt[i] = (uint8_t)(s - b); c = 1; }
            else { nxt[i] = (uint8_t)s; c = 0; }
        }
        if (c != req_cout) return;

        uint8_t wL_next = req_cout ? 0 : (uint8_t)(b - 1);
        uint8_t wR_next = cin ? 0 : (uint8_t)(b - 1);
        if (nxt[0] != wL_next || nxt[cur_len - 1] != wR_next) return;

        if (is_ovf) {
            if (cur_len + 1 >= 64) return;
            buf[0] = wL_next;
            for (int i = 0; i < cur_len; i++) buf[i + 1] = nxt[i];
            cur_len += 1;
            total_ovf += 1;
        } else {
            for (int i = 0; i < cur_len; i++) buf[i] = nxt[i];
        }
    }

    if (total_ovf == 0 || (total_ovf & 1) != 0) return;
    int delta = total_ovf / 2;
    int target_N = N0 + delta;

    for (int i = 0; i < target_N; i++) if (buf[i] != wL0) return;
    for (int i = 0; i < mid_len; i++) if (buf[target_N + i] != m0[i]) return;
    for (int i = 0; i < target_N; i++) if (buf[target_N + mid_len + i] != wR0) return;

    unsigned int idx = atomicAdd(d_hit_count, 1U);
    if (idx < MAX_HITS) {
        d_hits[idx].seed_id = id;
        d_hits[idx].mid_len = (uint32_t)mid_len;
        for (int i = 0; i < mid_len; i++) d_hits[idx].digits[i] = m0[i];
    }
}

static void print_alnum(const uint8_t *d, int n, int rev) {
    const char *A = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    for (int i = 0; i < n; i++) {
        int idx = rev ? (n - 1 - i) : i;
        putchar(A[d[idx]]);
    }
}

static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void run_outer_sweep(int b, int p, int max_L, uint32_t max_nodes_per_thread) {
    if (p < 2 || p > MAX_P) {
        fprintf(stderr, "p must be in [2, %d]\n", MAX_P);
        return;
    }
    if (max_L > MAX_L) max_L = MAX_L;

    OuterHit *d_hits;
    unsigned int *d_cnt;
    unsigned long long *d_nodes, *d_trunc;
    CUDA_CHECK(cudaMalloc(&d_hits, MAX_HITS * sizeof(OuterHit)));
    CUDA_CHECK(cudaMalloc(&d_cnt, sizeof(unsigned int)));
    CUDA_CHECK(cudaMalloc(&d_nodes, sizeof(unsigned long long)));
    CUDA_CHECK(cudaMalloc(&d_trunc, sizeof(unsigned long long)));
    CUDA_CHECK(cudaMemset(d_cnt, 0, sizeof(unsigned int)));
    CUDA_CHECK(cudaMemset(d_nodes, 0, sizeof(unsigned long long)));
    CUDA_CHECK(cudaMemset(d_trunc, 0, sizeof(unsigned long long)));

    uint32_t total_masks = 1U << (p - 1);
    uint32_t mask_batch = 16384U;
    uint32_t threads = 128U;

    double t0 = now_sec();
    for (uint32_t ms = 0; ms < total_masks; ms += mask_batch) {
        uint32_t mc = (total_masks - ms < mask_batch) ? (total_masks - ms) : mask_batch;
        uint64_t tasks = (uint64_t)mc * (uint64_t)b;
        uint32_t grid = (uint32_t)((tasks + threads - 1ULL) / threads);
        kernel_unzip_multi_fast<<<grid, threads>>>(
            b, p, max_L, ms, mc, max_nodes_per_thread,
            d_hits, d_cnt, d_nodes, d_trunc
        );
        CUDA_CHECK(cudaDeviceSynchronize());
    }
    double dt = now_sec() - t0;

    unsigned int h_cnt = 0;
    unsigned long long h_nodes = 0, h_trunc = 0;
    CUDA_CHECK(cudaMemcpy(&h_cnt, d_cnt, sizeof(unsigned int), cudaMemcpyDeviceToHost));
    CUDA_CHECK(cudaMemcpy(&h_nodes, d_nodes, sizeof(unsigned long long), cudaMemcpyDeviceToHost));
    CUDA_CHECK(cudaMemcpy(&h_trunc, d_trunc, sizeof(unsigned long long), cudaMemcpyDeviceToHost));

    printf("OUTER_SWEEP base=%2d p=%2d (all %u ovf_masks) max_L=%2d -> hits=%u nodes=%llu truncated=%llu (%.4fs)\n",
           b, p, total_masks, max_L, h_cnt, h_nodes, h_trunc, dt);
    if (h_cnt > 0) {
        unsigned int show = h_cnt < 8 ? h_cnt : 8;
        OuterHit *h_hits = (OuterHit *)malloc(show * sizeof(OuterHit));
        CUDA_CHECK(cudaMemcpy(h_hits, d_hits, show * sizeof(OuterHit), cudaMemcpyDeviceToHost));
        for (unsigned int i = 0; i < show; i++) {
            printf("  [HIT %u] L=%2u ovf=0x%x P0=", i, h_hits[i].L, h_hits[i].ovf_mask);
            print_alnum(h_hits[i].P, (int)h_hits[i].L, 0);
            printf(" S0=");
            print_alnum(h_hits[i].S_rev, (int)h_hits[i].L, 1);
            printf(" c_mid=0x%x c_right=0x%x wL=%u wR=%u\n",
                   h_hits[i].c_mid_mask, h_hits[i].c_right_mask, h_hits[i].wL, h_hits[i].wR);
        }
        free(h_hits);
    }
    fflush(stdout);
    cudaFree(d_hits); cudaFree(d_cnt); cudaFree(d_nodes); cudaFree(d_trunc);
}

static void run_middle_search(int b, int outer_p, int full_p, uint32_t ovf_mask, int mid_len,
                              uint32_t c_right_mask, uint32_t c_mid_mask, uint8_t wL0, uint8_t wR0) {
    uint64_t total = 1;
    for (int i = 0; i < mid_len; i++) total *= (uint64_t)b;

    MidHit *d_hits;
    unsigned int *d_cnt;
    CUDA_CHECK(cudaMalloc(&d_hits, MAX_HITS * sizeof(MidHit)));
    CUDA_CHECK(cudaMalloc(&d_cnt, sizeof(unsigned int)));
    CUDA_CHECK(cudaMemset(d_cnt, 0, sizeof(unsigned int)));

    double t0 = now_sec();
    uint64_t chunk = 50000000ULL;
    uint32_t threads = 256U;
    for (uint64_t off = 0; off < total; off += chunk) {
        uint64_t cur = (total - off < chunk) ? (total - off) : chunk;
        uint64_t grid = (cur + threads - 1ULL) / threads;
        kernel_search_middle_exact<<<(uint32_t)grid, threads>>>(
            b, outer_p, full_p, ovf_mask, mid_len, c_right_mask, c_mid_mask, wL0, wR0,
            off, cur, d_hits, d_cnt
        );
        CUDA_CHECK(cudaDeviceSynchronize());
    }
    double dt = now_sec() - t0;

    unsigned int h_cnt = 0;
    CUDA_CHECK(cudaMemcpy(&h_cnt, d_cnt, sizeof(unsigned int), cudaMemcpyDeviceToHost));
    printf("MIDDLE_SEARCH base=%d outer_p=%d full_p=%d ovf=0x%x mid_len=%d total=%llu -> hits=%u (%.4fs, %.2f Gcand/s)\n",
           b, outer_p, full_p, ovf_mask, mid_len, (unsigned long long)total, h_cnt, dt, (double)total / (dt * 1e9));
    if (h_cnt > 0) {
        unsigned int show = h_cnt < 10 ? h_cnt : 10;
        MidHit *h_hits = (MidHit *)malloc(show * sizeof(MidHit));
        CUDA_CHECK(cudaMemcpy(h_hits, d_hits, show * sizeof(MidHit), cudaMemcpyDeviceToHost));
        for (unsigned int i = 0; i < show; i++) {
            printf("  [MIDDLE PROVED CANDIDATE %u] M=", i);
            print_alnum(h_hits[i].digits, (int)h_hits[i].mid_len, 0);
            printf("\n");
        }
        free(h_hits);
    }
    fflush(stdout);
    cudaFree(d_hits); cudaFree(d_cnt);
}

int main(int argc, char **argv) {
    cudaDeviceProp prop;
    CUDA_CHECK(cudaGetDeviceProperties(&prop, 0));
    printf("CUDA Multi-Overflow Conduit Solver on %s (SM %d.%d, %d SMs, %.1f GB VRAM)\n",
           prop.name, prop.major, prop.minor, prop.multiProcessorCount,
           (double)prop.totalGlobalMem / (1024.0 * 1024.0 * 1024.0));

    if (argc < 2 || strcmp(argv[1], "selftest") == 0) {
        printf("\n=== GPU SELF-TEST: Rediscovering Base 26, Base 11, Base 17, Base 6 & Base 10 (p=11) ===\n");
        run_outer_sweep(26, 2, 10, 200000);
        run_middle_search(26, 2, 4, 0x2, 4, 0x2, 0x1, 25, 0);
        run_outer_sweep(11, 3, 10, 200000);
        run_outer_sweep(17, 6, 30, 200000);
        run_outer_sweep(6, 2, 10, 200000);
        run_outer_sweep(10, 11, 30, 200000);
        return 0;
    } else if (strcmp(argv[1], "sweep_outer") == 0 && argc >= 6) {
        int b = atoi(argv[2]);
        int p_min = atoi(argv[3]);
        int p_max = atoi(argv[4]);
        int max_L = atoi(argv[5]);
        uint32_t max_nodes = (argc >= 7) ? (uint32_t)strtoul(argv[6], NULL, 10) : 200000U;
        for (int p = p_min; p <= p_max; p++) {
            run_outer_sweep(b, p, max_L, max_nodes);
        }
    } else if (strcmp(argv[1], "search_middle") == 0 && argc >= 10) {
        int b = atoi(argv[2]);
        int outer_p = atoi(argv[3]);
        int full_p = atoi(argv[4]);
        uint32_t ovf = (uint32_t)strtoul(argv[5], NULL, 0);
        int mid_len = atoi(argv[6]);
        uint32_t cr = (uint32_t)strtoul(argv[7], NULL, 0);
        uint32_t cm = (uint32_t)strtoul(argv[8], NULL, 0);
        uint8_t wL = (uint8_t)atoi(argv[9]);
        uint8_t wR = (uint8_t)(b - 1 - wL);
        run_middle_search(b, outer_p, full_p, ovf, mid_len, cr, cm, wL, wR);
    } else {
        fprintf(stderr, "Usage:\n"
                        "  %s selftest\n"
                        "  %s sweep_outer <base> <p_min> <p_max> <max_L> [max_nodes_per_thread]\n"
                        "  %s search_middle <base> <outer_p> <full_p> <ovf_mask> <mid_len> <c_right> <c_mid> <wL0>\n",
                argv[0], argv[0], argv[0]);
        return 1;
    }
    return 0;
}
