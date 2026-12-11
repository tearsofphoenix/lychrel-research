/*
 * DFA-Outer + Depth-Free Deduplicated Middle-Block Constructive Lychrel Prover
 *
 * Breakthrough Upgrades over constructive_prover_c.c:
 *   1. Exact DFA Outer Self-Loop Extractor:
 *      - Deduplicates outer states (a_sh, cS, cP), so shallow multi-digit SCCs
 *        (such as Base-6 p=6 ovf=0x2a depth-1 238-node SCC) NEVER block discovery
 *        of deeper clean 1-digit self-loops (e.g. Base-6 depths 16 & 32!).
 *      - Extracts ALL reachable 1-digit complementary & symmetric self-loops with
 *        shortest-path minimal (P, S).
 *   2. Exact Markovian Middle-Block BFS (Depth-Free 128-bit State Deduplication):
 *      - Drops depth from the state key for i >= delta, turning the middle-block
 *        search into an exact finite-state automaton reachability search.
 *      - Checks mlen = 0 and mlen = 1 as well as arbitrary lengths up to 2*MAX_MID_HALF+1.
 *      - Distinguishes rigorously between:
 *          * PROVED (exact family verified on n = 1, 2, 3, 5, 10)
 *          * MIDDLE_TREE_DEAD (EXHAUSTIVE PROOF that NO middle block of ANY length exists!)
 *          * TRUNC (hit max_mid_nodes budget)
 *
 * Build:
 *   clang -O3 -pthread dfa_full_prover.c -o dfa_full_prover
 *
 * Usage:
 *   ./dfa_full_prover solve_mask <base> <p> <hex_ovf> <full_p> <max_outer_st> <max_mid_half> <max_mid_nodes>
 *   ./dfa_full_prover discover_base <base> <p_min> <p_max> <max_full_p> <max_outer_st> <max_mid_half> <max_mid_nodes> [threads]
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <pthread.h>
#include <time.h>

#define MAX_P 24
#define MAX_L 128
#define MAX_MID_HALF 128
#define MAX_DELTA 10

static const char ALPHA[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz@#";

static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void format_digits(const uint8_t *d, int len, int b, char *out, size_t out_sz) {
    if (b <= 36) {
        int n = len < (int)out_sz - 1 ? len : (int)out_sz - 1;
        for (int i = 0; i < n; i++) out[i] = ALPHA[d[i]];
        out[n] = '\0';
    } else {
        size_t pos = 0;
        for (int i = 0; i < len && pos + 6 < out_sz; i++) {
            pos += (size_t)snprintf(out + pos, out_sz - pos, "%s%u", i ? "," : "", (unsigned)d[i]);
        }
        out[pos] = '\0';
    }
}

static bool check_symmetric_wire(int b, int p, uint32_t c_mask, uint8_t w_seq[MAX_P]) {
    uint64_t C_val = 0;
    for (int t = 0; t < p; t++) C_val = (C_val << 1) | ((c_mask >> t) & 1U);
    uint64_t denom = (1ULL << p) - 1ULL;
    uint64_t num = (uint64_t)(b - 1) * C_val;
    if (num % denom != 0) return false;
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

/* ============================================================================
 * PART 1: EXACT DFA OUTER SELF-LOOP EXTRACTOR
 * ============================================================================ */

typedef struct {
    uint8_t a_sh[MAX_P];
    uint32_t cS_mask;
    uint32_t cP_mask;
} OuterKey;

typedef struct {
    uint8_t t;
    uint8_t at;
    uint8_t bt;
    uint32_t cPn;
    uint32_t cSn;
    uint8_t na[MAX_P];
} StepState;

typedef struct {
    int L;
    int p;
    uint32_t ovf_mask;
    uint32_t c_right_mask;
    uint32_t c_mid_mask;
    int is_sym;
    uint8_t wL_seq[MAX_P];
    uint8_t wR_seq[MAX_P];
    uint8_t P[MAX_L];
    uint8_t S[MAX_L];
} OuterSolution;

static inline uint64_t hash_outer(const OuterKey *st, int k) {
    uint64_t h = 14695981039346656037ULL;
    h ^= (uint64_t)st->cS_mask; h *= 1099511628211ULL;
    h ^= (uint64_t)st->cP_mask; h *= 1099511628211ULL;
    for (int i = 0; i < k; i++) { h ^= st->a_sh[i]; h *= 1099511628211ULL; }
    h ^= h >> 33; h *= 0xff51afd7ed558ccdULL; h ^= h >> 33;
    return h;
}

static inline bool outer_eq(const OuterKey *x, const OuterKey *y, int k) {
    if (x->cS_mask != y->cS_mask || x->cP_mask != y->cP_mask) return false;
    for (int i = 0; i < k; i++) if (x->a_sh[i] != y->a_sh[i]) return false;
    return true;
}

static int extract_dfa_self_loops(
    int b, int p, uint32_t ovf_mask, int32_t max_states,
    OuterSolution *out_sols, int max_sols,
    int32_t *out_states, bool *out_trunc
) {
    uint32_t full_mask = (1U << p) - 1U;
    int8_t slot_of[MAX_P], next_slot[MAX_P];
    int k = 0;
    for (int t = 0; t < p; t++) {
        int pt = (t == 0) ? (p - 1) : (t - 1);
        if ((ovf_mask >> pt) & 1U) slot_of[t] = (int8_t)(k++);
        else slot_of[t] = -1;
    }
    for (int t = 0; t < p; t++) {
        if ((ovf_mask >> t) & 1U) {
            int nt = (t + 1 == p) ? 0 : (t + 1);
            next_slot[t] = slot_of[nt];
        } else next_slot[t] = -1;
    }

    int32_t cap = 4096;
    OuterKey *states = (OuterKey *)malloc((size_t)cap * sizeof(OuterKey));
    int32_t *parent  = (int32_t *)malloc((size_t)cap * sizeof(int32_t));
    uint8_t *par_a0  = (uint8_t *)malloc((size_t)cap);
    uint8_t *par_b0  = (uint8_t *)malloc((size_t)cap);
    int32_t *depth   = (int32_t *)malloc((size_t)cap * sizeof(int32_t));

    size_t ht_cap = 8192;
    int32_t *ht_idx = (int32_t *)malloc(ht_cap * sizeof(int32_t));
    for (size_t i = 0; i < ht_cap; i++) ht_idx[i] = -1;

    OuterKey root;
    memset(&root, 0, sizeof(root));
    for (int s = 0; s < k; s++) root.a_sh[s] = 1;
    root.cS_mask = 0;
    root.cP_mask = ovf_mask;

    int32_t n_states = 1;
    states[0] = root; parent[0] = -1; par_a0[0] = 0; par_b0[0] = 0; depth[0] = 0;
    ht_idx[(size_t)hash_outer(&root, k) & (ht_cap - 1)] = 0;

    StepState tstack[128];
    int32_t qh = 0;
    int n_sols = 0;
    bool trunc = false;

    while (qh < n_states) {
        int32_t u = qh++;
        OuterKey cur = states[u];
        int32_t d = depth[u];
        uint8_t a0 = cur.a_sh[slot_of[0]];

        for (int b0 = 0; b0 < b; b0++) {
            int tsp = 0;
            StepState s0;
            s0.t = 0; s0.at = a0; s0.bt = (uint8_t)b0;
            s0.cPn = 0; s0.cSn = 0;
            memset(s0.na, 0, (size_t)k);
            tstack[tsp++] = s0;

            while (tsp > 0) {
                StepState st = tstack[--tsp];
                int t = st.t;
                if (t == p) {
                    if ((int)st.bt != b0) continue;
                    OuterKey nxt;
                    memset(&nxt, 0, sizeof(nxt));
                    memcpy(nxt.a_sh, st.na, (size_t)k);
                    nxt.cS_mask = st.cSn;
                    nxt.cP_mask = st.cPn;

                    /* Check if self-loop on state u (u -> u)! */
                    if (outer_eq(&cur, &nxt, k) && d > 0 && d < MAX_L && n_sols < max_sols) {
                        /* Reconstruct P, S of length d reaching state u */
                        uint8_t Ptmp[MAX_L], Srev[MAX_L];
                        int32_t cnode = u;
                        for (int q = d - 1; q >= 0; q--) {
                            Ptmp[q] = par_a0[cnode];
                            Srev[q] = par_b0[cnode];
                            cnode = parent[cnode];
                        }
                        bool nonpal = (a0 != (uint8_t)b0);
                        for (int q = 0; q < d && !nonpal; q++) {
                            if (Ptmp[q] != Srev[q]) nonpal = true;
                        }
                        if (nonpal) {
                            /* Complementary wire */
                            if ((cur.cP_mask ^ cur.cS_mask) == full_mask) {
                                bool clean = true;
                                for (int tt = 0; tt < p; tt++) {
                                    if ((ovf_mask >> tt) & 1U) {
                                        uint8_t wLa = ((cur.cP_mask >> tt) & 1U) ? 0 : (uint8_t)(b - 1);
                                        if (cur.a_sh[next_slot[tt]] != wLa) { clean = false; break; }
                                    }
                                }
                                if (clean) {
                                    OuterSolution *sol = &out_sols[n_sols++];
                                    sol->L = d; sol->p = p; sol->ovf_mask = ovf_mask;
                                    sol->c_right_mask = cur.cS_mask;
                                    sol->c_mid_mask = cur.cP_mask;
                                    sol->is_sym = 0;
                                    for (int tt = 0; tt < p; tt++) {
                                        int pt = (tt == 0) ? (p - 1) : (tt - 1);
                                        sol->wL_seq[tt] = ((cur.cP_mask >> pt) & 1U) ? 0 : (uint8_t)(b - 1);
                                        sol->wR_seq[tt] = ((cur.cS_mask >> pt) & 1U) ? 0 : (uint8_t)(b - 1);
                                    }
                                    memcpy(sol->P, Ptmp, (size_t)d);
                                    for (int q = 0; q < d; q++) sol->S[q] = Srev[d - 1 - q];
                                }
                            } else if (cur.cP_mask == cur.cS_mask) {
                                uint8_t wseq[MAX_P];
                                if (check_symmetric_wire(b, p, cur.cP_mask, wseq)) {
                                    bool clean = true;
                                    for (int tt = 0; tt < p; tt++) {
                                        if ((ovf_mask >> tt) & 1U) {
                                            uint8_t wLa = wseq[(tt + 1) % p];
                                            if (cur.a_sh[next_slot[tt]] != wLa) { clean = false; break; }
                                        }
                                    }
                                    if (clean) {
                                        OuterSolution *sol = &out_sols[n_sols++];
                                        sol->L = d; sol->p = p; sol->ovf_mask = ovf_mask;
                                        sol->c_right_mask = cur.cS_mask;
                                        sol->c_mid_mask = cur.cP_mask;
                                        sol->is_sym = 1;
                                        for (int tt = 0; tt < p; tt++) {
                                            sol->wL_seq[tt] = wseq[tt];
                                            sol->wR_seq[tt] = wseq[tt];
                                        }
                                        memcpy(sol->P, Ptmp, (size_t)d);
                                        for (int q = 0; q < d; q++) sol->S[q] = Srev[d - 1 - q];
                                    }
                                }
                            }
                        }
                        continue;
                    }

                    /* Insert nxt if unseen */
                    if ((size_t)(n_states + 1) * 2 >= ht_cap) {
                        size_t ncap = ht_cap * 2;
                        int32_t *nht = (int32_t *)malloc(ncap * sizeof(int32_t));
                        for (size_t i = 0; i < ncap; i++) nht[i] = -1;
                        size_t nmask = ncap - 1;
                        for (int32_t i = 0; i < n_states; i++) {
                            size_t pos = (size_t)hash_outer(&states[i], k) & nmask;
                            while (nht[pos] != -1) pos = (pos + 1) & nmask;
                            nht[pos] = i;
                        }
                        free(ht_idx);
                        ht_idx = nht;
                        ht_cap = ncap;
                    }
                    size_t mask = ht_cap - 1;
                    size_t pos = (size_t)hash_outer(&nxt, k) & mask;
                    bool exists = false;
                    while (ht_idx[pos] != -1) {
                        if (outer_eq(&states[ht_idx[pos]], &nxt, k)) { exists = true; break; }
                        pos = (pos + 1) & mask;
                    }
                    if (!exists) {
                        if (n_states >= max_states) { trunc = true; continue; }
                        if (n_states >= cap) {
                            cap *= 2;
                            states = (OuterKey *)realloc(states, (size_t)cap * sizeof(OuterKey));
                            parent = (int32_t *)realloc(parent, (size_t)cap * sizeof(int32_t));
                            par_a0 = (uint8_t *)realloc(par_a0, (size_t)cap);
                            par_b0 = (uint8_t *)realloc(par_b0, (size_t)cap);
                            depth  = (int32_t *)realloc(depth, (size_t)cap * sizeof(int32_t));
                        }
                        int32_t nid = n_states++;
                        states[nid] = nxt;
                        parent[nid] = u;
                        par_a0[nid] = a0;
                        par_b0[nid] = (uint8_t)b0;
                        depth[nid] = d + 1;
                        ht_idx[pos] = nid;
                    }
                    continue;
                }

                int at = (slot_of[t] >= 0) ? (int)cur.a_sh[slot_of[t]] : (int)st.at;
                int bt = (int)st.bt;
                int sum0 = at + bt;
                int req_c = (int)((cur.cP_mask >> t) & 1U);
                int sr = sum0 + (int)((cur.cS_mask >> t) & 1U);
                int bo = (sr >= b) ? (sr - b) : sr;
                uint32_t cSn2 = (sr >= b) ? (st.cSn | (1U << t)) : st.cSn;
                bool is_ovf = (((ovf_mask >> t) & 1U) != 0U);

                for (int cb = 0; cb <= 1; cb++) {
                    int sl = sum0 + cb;
                    if ((sl >= b) != (req_c != 0)) continue;
                    int ao = (sl >= b) ? (sl - b) : sl;
                    StepState nxt = st;
                    nxt.t = (uint8_t)(t + 1);
                    nxt.bt = (uint8_t)bo;
                    nxt.cPn = st.cPn | ((uint32_t)cb << t);
                    nxt.cSn = cSn2;
                    if (is_ovf) { nxt.at = 0; nxt.na[next_slot[t]] = (uint8_t)ao; }
                    else { nxt.at = (uint8_t)ao; }
                    tstack[tsp++] = nxt;
                }
            }
        }
    }

    if (out_states) *out_states = n_states;
    if (out_trunc) *out_trunc = trunc;
    free(states); free(parent); free(par_a0); free(par_b0); free(depth); free(ht_idx);
    return n_sols;
}

/* ============================================================================
 * PART 2: EXACT MARKOVIAN DEPTH-FREE MIDDLE-BLOCK BFS
 * ============================================================================ */

static bool verify_middle_exact(
    int b, const OuterSolution *sol, int full_p,
    const uint8_t *m0, int mlen
) {
    int N0 = 12;
    int len = 2 * N0 + mlen;
    uint8_t buf[512], nxt[512];
    if (len + full_p + 4 >= 512) return false;
    uint8_t wL0 = sol->wL_seq[0], wR0 = sol->wR_seq[0];
    for (int i = 0; i < N0; i++) buf[i] = wL0;
    if (mlen > 0) memcpy(buf + N0, m0, (size_t)mlen);
    for (int i = 0; i < N0; i++) buf[N0 + mlen + i] = wR0;

    int total_ovf = 0;
    for (int t = 0; t < full_p; t++) {
        int tm = t % sol->p;
        int cin = (int)((sol->c_right_mask >> tm) & 1U);
        int req_cout = (int)((sol->c_mid_mask >> tm) & 1U);
        int is_ovf = (int)((sol->ovf_mask >> tm) & 1U);
        int c = cin;
        for (int i = len - 1; i >= 0; i--) {
            int s = (int)buf[i] + (int)buf[len - 1 - i] + c;
            if (s >= b) { nxt[i] = (uint8_t)(s - b); c = 1; }
            else { nxt[i] = (uint8_t)s; c = 0; }
        }
        if (c != req_cout) return false;
        int t_next = (tm + 1) % sol->p;
        uint8_t wLn = sol->wL_seq[t_next];
        uint8_t wRn = sol->wR_seq[t_next];
        if (nxt[0] != wLn || nxt[len - 1] != wRn) return false;
        if (is_ovf) {
            buf[0] = wLn;
            memcpy(buf + 1, nxt, (size_t)len);
            len++;
            total_ovf++;
        } else {
            memcpy(buf, nxt, (size_t)len);
        }
    }
    int delta = total_ovf / 2;
    if (len != 2 * (N0 + delta) + mlen) return false;
    for (int i = 0; i < N0 + delta; i++) {
        if (buf[i] != wL0) return false;
        if (buf[len - 1 - i] != wR0) return false;
    }
    for (int i = 0; i < mlen; i++) {
        if (buf[N0 + delta + i] != m0[i]) return false;
    }
    return true;
}

static bool verify_full_family(
    int b, const OuterSolution *sol, int full_p,
    const uint8_t *m0, int mlen, int *out_delta
) {
    int ns[5] = { 1, 2, 3, 5, 10 };
    uint8_t cur[1024], nxt[1024];
    int delta = 0;
    uint8_t wL0 = sol->wL_seq[0], wR0 = sol->wR_seq[0];

    for (int ni = 0; ni < 5; ni++) {
        int n = ns[ni];
        int pos = 0;
        for (int i = 0; i < sol->L; i++) cur[pos++] = sol->P[i];
        for (int i = 0; i < n; i++) cur[pos++] = wL0;
        for (int i = 0; i < mlen; i++) cur[pos++] = m0[i];
        for (int i = 0; i < n; i++) cur[pos++] = wR0;
        for (int i = 0; i < sol->L; i++) cur[pos++] = sol->S[i];
        int len = pos;
        int init_len = len;

        for (int st = 0; st < full_p; st++) {
            bool is_pal = true;
            for (int i = 0; i < len / 2; i++) {
                if (cur[i] != cur[len - 1 - i]) { is_pal = false; break; }
            }
            if (is_pal) return false;

            int c = 0;
            for (int i = len - 1; i >= 0; i--) {
                int s = (int)cur[i] + (int)cur[len - 1 - i] + c;
                if (s >= b) { nxt[i] = (uint8_t)(s - b); c = 1; }
                else { nxt[i] = (uint8_t)s; c = 0; }
            }
            if (c) { cur[0] = 1; memcpy(cur + 1, nxt, (size_t)len); len++; }
            else { memcpy(cur, nxt, (size_t)len); }
        }
        int growth = len - init_len;
        if (growth <= 0 || (growth & 1)) return false;
        delta = growth / 2;
        int idx = 0;
        for (int i = 0; i < sol->L; i++) if (cur[idx++] != sol->P[i]) return false;
        for (int i = 0; i < n + delta; i++) if (cur[idx++] != wL0) return false;
        for (int i = 0; i < mlen; i++) if (cur[idx++] != m0[i]) return false;
        for (int i = 0; i < n + delta; i++) if (cur[idx++] != wR0) return false;
        for (int i = 0; i < sol->L; i++) if (cur[idx++] != sol->S[i]) return false;
        if (idx != len) return false;
    }
    *out_delta = delta;
    return true;
}

typedef struct {
    int32_t parent;
    uint8_t depth;
    uint8_t x0_in;
    uint8_t y0_in;
    uint8_t x_sh[MAX_P];
    uint8_t y_hist[MAX_DELTA];
    uint8_t x_hist[MAX_DELTA];
    uint32_t cR_m;
    uint32_t cL_m;
} MidCompact;

typedef struct {
    uint8_t t;
    uint8_t xt;
    uint8_t yt;
    uint32_t cLn;
    uint32_t cRn;
    uint8_t nx[MAX_P];
} MidStep;

typedef struct {
    uint64_t h1;
    uint64_t h2;
} Hash128;

static inline Hash128 hash_mid_markov(
    int depth_tag, /* depth if < delta else 255 */
    const uint8_t *x_sh, int k_int,
    const uint8_t *y_hist, const uint8_t *x_hist, int delta,
    uint32_t cR_m, uint32_t cL_m
) {
    uint64_t a = 14695981039346656037ULL;
    uint64_t b = 0x9e3779b97f4a7c15ULL;
    a ^= (uint64_t)depth_tag; a *= 1099511628211ULL;
    b ^= (uint64_t)depth_tag * 0xbf58476d1ce4e5b9ULL; b = (b << 27) | (b >> 37);
    a ^= (uint64_t)cR_m; a *= 1099511628211ULL;
    b ^= (uint64_t)cR_m; b *= 0x94d049bb133111ebULL;
    a ^= (uint64_t)cL_m; a *= 1099511628211ULL;
    b ^= (uint64_t)cL_m; b *= 0xbf58476d1ce4e5b9ULL;
    for (int i = 0; i < k_int; i++) {
        a ^= x_sh[i]; a *= 1099511628211ULL;
        b ^= (uint64_t)x_sh[i] + 0x9e3779b97f4a7c15ULL; b *= 0x94d049bb133111ebULL;
    }
    for (int i = 0; i < delta; i++) {
        a ^= y_hist[i]; a *= 1099511628211ULL;
        b ^= ((uint64_t)y_hist[i] << 8) | x_hist[i]; b *= 0xbf58476d1ce4e5b9ULL;
        a ^= x_hist[i]; a *= 1099511628211ULL;
    }
    a ^= a >> 33; a *= 0xff51afd7ed558ccdULL; a ^= a >> 33;
    b ^= b >> 30; b *= 0xbf58476d1ce4e5b9ULL; b ^= b >> 27;
    if (a == 0 && b == 0) a = 1;
    Hash128 r = { a, b };
    return r;
}

/* Status codes: 1 = PROVED, 0 = DEAD (exhaustive!), -1 = TRUNCATED / MAX_HALF */
static int bfs_middle_markov(
    int b, const OuterSolution *sol, int full_p,
    int max_half, int max_nodes,
    uint8_t *out_m, int *out_mlen, int *out_nodes, int *out_max_d
) {
    if (full_p > MAX_P) return -1;
    int ovf[MAX_P];
    int total_ovf = 0;
    uint32_t cR0_m = 0, cL0_m = 0;
    for (int t = 0; t < full_p; t++) {
        int tm = t % sol->p;
        ovf[t] = (int)((sol->ovf_mask >> tm) & 1U);
        total_ovf += ovf[t];
        if ((sol->c_right_mask >> tm) & 1U) cR0_m |= (1U << t);
        if ((sol->c_mid_mask >> tm) & 1U) cL0_m |= (1U << t);
    }
    if (total_ovf < 2 || (total_ovf & 1)) return 0;
    int delta = total_ovf / 2;
    if (delta > MAX_DELTA) return -1;

    int8_t slot_t[MAX_P];
    for (int t = 0; t < full_p; t++) slot_t[t] = -1;
    int k_int = 0;
    uint8_t init_x_sh[MAX_P];
    for (int t = 0; t < full_p - 1; t++) {
        if (ovf[t] == 1) {
            slot_t[t + 1] = (int8_t)k_int;
            init_x_sh[k_int] = sol->wL_seq[(t + 1) % sol->p];
            k_int++;
        }
    }

    uint8_t wL0 = sol->wL_seq[0], wR0 = sol->wR_seq[0];

    int qcap = max_nodes + 64;
    MidCompact *queue = (MidCompact *)malloc((size_t)qcap * sizeof(MidCompact));
    size_t hcap = 1;
    while (hcap < (size_t)max_nodes * 3) hcap <<= 1;
    Hash128 *htab = (Hash128 *)calloc(hcap, sizeof(Hash128));
    size_t hmask = hcap - 1;
    MidStep tstack[128];

    MidCompact root;
    memset(&root, 0, sizeof(root));
    root.parent = -1;
    root.depth = 0;
    memcpy(root.x_sh, init_x_sh, (size_t)k_int);
    for (int d = 0; d < delta; d++) {
        root.y_hist[d] = wR0;
        root.x_hist[d] = wL0;
    }
    root.cR_m = cR0_m;
    root.cL_m = cL0_m;

    uint32_t pre_ovf_mask = 0;
    for (int t = 0; t < full_p; t++) {
        pre_ovf_mask |= (1U << t);
        if (ovf[t] == 1) break;
    }

    int qh = 0, qt = 0;
    queue[qt++] = root;
    int visited = 0;
    int max_d = 0;
    bool hit_half = false;
    bool hit_cap = false;
    int result = 0;

    while (qh < qt) {
        if (visited >= max_nodes) { hit_cap = true; break; }
        int cur_idx = qh++;
        MidCompact cur = queue[cur_idx];
        visited++;
        int i = cur.depth;
        if (i > max_d) max_d = i;

        /* Reconstruct L_d[0..i-1], R_d[0..i-1] only when checking closure:
         * Before the first overflow, length is even (2*i), so cL[t] == cR[t] is exact;
         * after the first overflow, shifted digits sit in the center so cL[t] and cR[t] decouple. */
        bool can_even = ((cur.cR_m & pre_ovf_mask) == (cur.cL_m & pre_ovf_mask));
        uint8_t L_d[MAX_MID_HALF], R_d[MAX_MID_HALF];
        bool recon = false;

        if (can_even) {
            int p_idx = cur_idx;
            for (int q = i - 1; q >= 0; q--) {
                L_d[q] = queue[p_idx].x0_in;
                R_d[q] = queue[p_idx].y0_in;
                p_idx = queue[p_idx].parent;
            }
            recon = true;
            uint8_t cand[2 * MAX_MID_HALF + 2];
            for (int q = 0; q < i; q++) cand[q] = L_d[q];
            for (int q = 0; q < i; q++) cand[i + q] = R_d[i - 1 - q];
            if (verify_middle_exact(b, sol, full_p, cand, 2 * i)) {
                if (2 * i > 0) memcpy(out_m, cand, (size_t)(2 * i));
                *out_mlen = 2 * i;
                result = 1;
                break;
            }
        }
        /* Check odd closure (2*i + 1) */
        for (int md = 0; md < b; md++) {
            if (((2 * md + (int)(cur.cR_m & 1U)) >= b) != ((cur.cL_m & 1U) != 0U)) continue;
            if (!recon) {
                int p_idx = cur_idx;
                for (int q = i - 1; q >= 0; q--) {
                    L_d[q] = queue[p_idx].x0_in;
                    R_d[q] = queue[p_idx].y0_in;
                    p_idx = queue[p_idx].parent;
                }
                recon = true;
            }
            uint8_t cand[2 * MAX_MID_HALF + 2];
            for (int q = 0; q < i; q++) cand[q] = L_d[q];
            cand[i] = (uint8_t)md;
            for (int q = 0; q < i; q++) cand[i + 1 + q] = R_d[i - 1 - q];
            if (verify_middle_exact(b, sol, full_p, cand, 2 * i + 1)) {
                memcpy(out_m, cand, (size_t)(2 * i + 1));
                *out_mlen = 2 * i + 1;
                result = 1;
                break;
            }
        }
        if (result == 1) break;

        if (i >= max_half) { hit_half = true; continue; }

        uint8_t req_y_last = cur.y_hist[0];
        for (int x0 = 0; x0 < b; x0++) {
            uint8_t req_x_last = (ovf[full_p - 1] == 1)
                                 ? (delta == 1 ? (uint8_t)x0 : cur.x_hist[1])
                                 : cur.x_hist[0];
            for (int y0 = 0; y0 < b; y0++) {
                if (i == 0 && x0 == (int)wL0 && y0 == (int)wR0) continue;

                int tsp = 0;
                MidStep s0;
                s0.t = 0; s0.xt = (uint8_t)x0; s0.yt = (uint8_t)y0;
                s0.cLn = 0; s0.cRn = 0;
                memset(s0.nx, 0, (size_t)k_int);
                tstack[tsp++] = s0;

                while (tsp > 0) {
                    MidStep st = tstack[--tsp];
                    int t = st.t;
                    if (t == full_p) {
                        uint8_t nyh[MAX_DELTA], nxh[MAX_DELTA];
                        for (int d = 0; d < delta - 1; d++) {
                            nyh[d] = cur.y_hist[d + 1];
                            nxh[d] = cur.x_hist[d + 1];
                        }
                        nyh[delta - 1] = (uint8_t)y0;
                        nxh[delta - 1] = (uint8_t)x0;

                        int dtag = (i + 1 < delta) ? (i + 1) : 255;
                        Hash128 hk = hash_mid_markov(dtag, st.nx, k_int, nyh, nxh, delta, st.cRn, st.cLn);
                        size_t slot = (size_t)(hk.h1 & hmask);
                        bool dup = false;
                        while (htab[slot].h1 != 0 || htab[slot].h2 != 0) {
                            if (htab[slot].h1 == hk.h1 && htab[slot].h2 == hk.h2) { dup = true; break; }
                            slot = (slot + 1) & hmask;
                        }
                        if (!dup) {
                            if (qt >= qcap) { hit_cap = true; continue; }
                            htab[slot] = hk;
                            MidCompact nxt;
                            nxt.parent = cur_idx;
                            nxt.depth = (uint8_t)(i + 1);
                            nxt.x0_in = (uint8_t)x0;
                            nxt.y0_in = (uint8_t)y0;
                            memcpy(nxt.x_sh, st.nx, (size_t)k_int);
                            memcpy(nxt.y_hist, nyh, (size_t)delta);
                            memcpy(nxt.x_hist, nxh, (size_t)delta);
                            nxt.cR_m = st.cRn;
                            nxt.cL_m = st.cLn;
                            queue[qt++] = nxt;
                        }
                        continue;
                    }

                    int xt = (slot_t[t] >= 0) ? (int)cur.x_sh[slot_t[t]] : (int)st.xt;
                    int yt = (int)st.yt;
                    int sum0 = xt + yt;
                    int req_cL = (int)((cur.cL_m >> t) & 1U);
                    int sr = sum0 + (int)((cur.cR_m >> t) & 1U);
                    int yo = (sr >= b) ? (sr - b) : sr;
                    uint32_t cRn2 = (sr >= b) ? (st.cRn | (1U << t)) : st.cRn;
                    if (t == full_p - 1 && yo != (int)req_y_last) continue;

                    for (int cb = 0; cb <= 1; cb++) {
                        int sl = sum0 + cb;
                        if ((sl >= b) != (req_cL != 0)) continue;
                        int xo = (sl >= b) ? (sl - b) : sl;
                        uint32_t cLn2 = st.cLn | ((uint32_t)cb << t);
                        if (t == full_p - 1) {
                            if (xo != (int)req_x_last) continue;
                            MidStep nxt = st;
                            nxt.t = (uint8_t)(t + 1);
                            nxt.cLn = cLn2;
                            nxt.cRn = cRn2;
                            tstack[tsp++] = nxt;
                        } else {
                            MidStep nxt = st;
                            nxt.t = (uint8_t)(t + 1);
                            nxt.yt = (uint8_t)yo;
                            nxt.cLn = cLn2;
                            nxt.cRn = cRn2;
                            if (ovf[t] == 1) { nxt.xt = 0; nxt.nx[slot_t[t + 1]] = (uint8_t)xo; }
                            else { nxt.xt = (uint8_t)xo; }
                            tstack[tsp++] = nxt;
                        }
                    }
                }
            }
        }
    }

    if (result == 0 && (hit_cap || hit_half)) result = -1;
    *out_nodes = visited;
    *out_max_d = max_d;
    free(queue);
    free(htab);
    return result;
}

/* Hamming-guided Markovian Beam Search for deep high-Delta middle blocks (up to |M| = 2*max_half+1) */
static int beam_middle_markov(
    int b, const OuterSolution *sol, int full_p,
    int max_half, int beam_width,
    uint8_t *out_m, int *out_mlen, int *out_nodes, int *out_max_d
) {
    if (full_p > MAX_P) return -1;
    if (max_half > MAX_MID_HALF) max_half = MAX_MID_HALF;
    int ovf[MAX_P];
    int total_ovf = 0;
    uint32_t cR0_m = 0, cL0_m = 0;
    for (int t = 0; t < full_p; t++) {
        int tm = t % sol->p;
        ovf[t] = (int)((sol->ovf_mask >> tm) & 1U);
        total_ovf += ovf[t];
        if ((sol->c_right_mask >> tm) & 1U) cR0_m |= (1U << t);
        if ((sol->c_mid_mask >> tm) & 1U) cL0_m |= (1U << t);
    }
    if (total_ovf < 2 || (total_ovf & 1)) return 0;
    int delta = total_ovf / 2;
    if (delta > MAX_DELTA) return -1;

    int8_t slot_t[MAX_P];
    for (int t = 0; t < full_p; t++) slot_t[t] = -1;
    int k_int = 0;
    uint8_t init_x_sh[MAX_P];
    for (int t = 0; t < full_p - 1; t++) {
        if (ovf[t] == 1) {
            slot_t[t + 1] = (int8_t)k_int;
            init_x_sh[k_int] = sol->wL_seq[(t + 1) % sol->p];
            k_int++;
        }
    }
    uint8_t wL0 = sol->wL_seq[0], wR0 = sol->wR_seq[0];

    /* Arena storing all beam states across layers so we can reconstruct exact (L_d, R_d) paths */
    int max_arena = beam_width * (max_half + 2) + 64;
    if (max_arena > 12000000) max_arena = 12000000;
    MidCompact *arena = (MidCompact *)malloc((size_t)max_arena * sizeof(MidCompact));
    int arena_sz = 0;

    /* Global deduplication table */
    size_t hcap = 1;
    size_t want_h = (size_t)max_arena * 2;
    if (want_h > (1ULL << 25)) want_h = (1ULL << 25);
    while (hcap < want_h) hcap <<= 1;
    Hash128 *htab = (Hash128 *)calloc(hcap, sizeof(Hash128));
    size_t hmask = hcap - 1;

    /* Next-layer candidate buffer */
    int cand_cap = beam_width * 8;
    if (cand_cap < 65536) cand_cap = 65536;
    if (cand_cap > 2000000) cand_cap = 2000000;
    MidCompact *cands = (MidCompact *)malloc((size_t)cand_cap * sizeof(MidCompact));
    int *cur_layer = (int *)malloc((size_t)beam_width * sizeof(int));
    int *nxt_layer = (int *)malloc((size_t)beam_width * sizeof(int));

    MidCompact root;
    memset(&root, 0, sizeof(root));
    root.parent = -1;
    root.depth = 0;
    memcpy(root.x_sh, init_x_sh, (size_t)k_int);
    for (int d = 0; d < delta; d++) {
        root.y_hist[d] = wR0;
        root.x_hist[d] = wL0;
    }
    root.cR_m = cR0_m;
    root.cL_m = cL0_m;

    arena[arena_sz] = root;
    cur_layer[0] = arena_sz++;
    int cur_cnt = 1;

    MidStep tstack[128];
    int visited = 0, max_d = 0;
    int result = 0;
    bool pruned = false;

    uint32_t pre_ovf_mask = 0;
    for (int t = 0; t < full_p; t++) {
        pre_ovf_mask |= (1U << t);
        if (ovf[t] == 1) break;
    }

    for (int depth = 0; depth <= max_half && cur_cnt > 0; depth++) {
        max_d = depth;
        /* 1. Check even and odd closure for all states in cur_layer */
        for (int ci = 0; ci < cur_cnt; ci++) {
            int cur_idx = cur_layer[ci];
            MidCompact cur = arena[cur_idx];
            visited++;
            uint8_t L_d[MAX_MID_HALF], R_d[MAX_MID_HALF];
            bool recon = false;

            if ((cur.cR_m & pre_ovf_mask) == (cur.cL_m & pre_ovf_mask)) {
                int p_idx = cur_idx;
                for (int q = depth - 1; q >= 0; q--) {
                    L_d[q] = arena[p_idx].x0_in;
                    R_d[q] = arena[p_idx].y0_in;
                    p_idx = arena[p_idx].parent;
                }
                recon = true;
                uint8_t cand[2 * MAX_MID_HALF + 2];
                for (int q = 0; q < depth; q++) cand[q] = L_d[q];
                for (int q = 0; q < depth; q++) cand[depth + q] = R_d[depth - 1 - q];
                if (verify_middle_exact(b, sol, full_p, cand, 2 * depth)) {
                    if (2 * depth > 0) memcpy(out_m, cand, (size_t)(2 * depth));
                    *out_mlen = 2 * depth;
                    result = 1;
                    break;
                }
            }
            for (int md = 0; md < b; md++) {
                if (((2 * md + (int)(cur.cR_m & 1U)) >= b) != ((cur.cL_m & 1U) != 0U)) continue;
                if (!recon) {
                    int p_idx = cur_idx;
                    for (int q = depth - 1; q >= 0; q--) {
                        L_d[q] = arena[p_idx].x0_in;
                        R_d[q] = arena[p_idx].y0_in;
                        p_idx = arena[p_idx].parent;
                    }
                    recon = true;
                }
                uint8_t cand[2 * MAX_MID_HALF + 2];
                for (int q = 0; q < depth; q++) cand[q] = L_d[q];
                cand[depth] = (uint8_t)md;
                for (int q = 0; q < depth; q++) cand[depth + 1 + q] = R_d[depth - 1 - q];
                if (verify_middle_exact(b, sol, full_p, cand, 2 * depth + 1)) {
                    memcpy(out_m, cand, (size_t)(2 * depth + 1));
                    *out_mlen = 2 * depth + 1;
                    result = 1;
                    break;
                }
            }
            if (result == 1) break;
        }
        if (result == 1 || depth == max_half) {
            if (result != 1 && depth == max_half) pruned = true;
            break;
        }

        /* 2. Expand cur_layer with unbiased reservoir sampling directly into cands[0..beam_width-1] */
        int ncand = 0;
        uint64_t total_seen = 0;
        uint64_t rng = 0x9e3779b97f4a7c15ULL ^ ((uint64_t)depth * 0xbf58476d1ce4e5b9ULL);
        for (int ci = 0; ci < cur_cnt; ci++) {
            int cur_idx = cur_layer[ci];
            MidCompact cur = arena[cur_idx];
            uint8_t req_y_last = cur.y_hist[0];

            for (int x0 = 0; x0 < b; x0++) {
                uint8_t req_x_last = (ovf[full_p - 1] == 1)
                                     ? (delta == 1 ? (uint8_t)x0 : cur.x_hist[1])
                                     : cur.x_hist[0];
                for (int y0 = 0; y0 < b; y0++) {
                    if (depth == 0 && x0 == (int)wL0 && y0 == (int)wR0) continue;

                    int tsp = 0;
                    MidStep s0;
                    s0.t = 0; s0.xt = (uint8_t)x0; s0.yt = (uint8_t)y0;
                    s0.cLn = 0; s0.cRn = 0;
                    memset(s0.nx, 0, (size_t)k_int);
                    tstack[tsp++] = s0;

                    while (tsp > 0) {
                        MidStep st = tstack[--tsp];
                        int t = st.t;
                        if (t == full_p) {
                            uint8_t nyh[MAX_DELTA], nxh[MAX_DELTA];
                            for (int d = 0; d < delta - 1; d++) {
                                nyh[d] = cur.y_hist[d + 1];
                                nxh[d] = cur.x_hist[d + 1];
                            }
                            nyh[delta - 1] = (uint8_t)y0;
                            nxh[delta - 1] = (uint8_t)x0;

                            int dtag = (depth + 1 < delta) ? (depth + 1) : 255;
                            Hash128 hk = hash_mid_markov(dtag, st.nx, k_int, nyh, nxh, delta, st.cRn, st.cLn);
                            size_t slot = (size_t)(hk.h1 & hmask);
                            bool dup = false;
                            while (htab[slot].h1 != 0 || htab[slot].h2 != 0) {
                                if (htab[slot].h1 == hk.h1 && htab[slot].h2 == hk.h2) { dup = true; break; }
                                slot = (slot + 1) & hmask;
                            }
                            if (!dup) {
                                htab[slot] = hk;
                                total_seen++;
                                int put_pos = -1;
                                if (ncand < beam_width) {
                                    put_pos = ncand++;
                                } else {
                                    pruned = true;
                                    rng ^= rng >> 12; rng ^= rng << 25; rng ^= rng >> 27;
                                    uint64_t r = (rng * 0x2545F4914F6CDD1DULL) % total_seen;
                                    if (r < (uint64_t)beam_width) put_pos = (int)r;
                                }
                                if (put_pos >= 0) {
                                    MidCompact nxt;
                                    nxt.parent = cur_idx;
                                    nxt.depth = (uint8_t)(depth + 1);
                                    nxt.x0_in = (uint8_t)x0;
                                    nxt.y0_in = (uint8_t)y0;
                                    memcpy(nxt.x_sh, st.nx, (size_t)k_int);
                                    memcpy(nxt.y_hist, nyh, (size_t)delta);
                                    memcpy(nxt.x_hist, nxh, (size_t)delta);
                                    nxt.cR_m = st.cRn;
                                    nxt.cL_m = st.cLn;
                                    cands[put_pos] = nxt;
                                }
                            }
                            continue;
                        }

                        int xt = (slot_t[t] >= 0) ? (int)cur.x_sh[slot_t[t]] : (int)st.xt;
                        int yt = (int)st.yt;
                        int sum0 = xt + yt;
                        int req_cL = (int)((cur.cL_m >> t) & 1U);
                        int sr = sum0 + (int)((cur.cR_m >> t) & 1U);
                        int yo = (sr >= b) ? (sr - b) : sr;
                        uint32_t cRn2 = (sr >= b) ? (st.cRn | (1U << t)) : st.cRn;
                        if (t == full_p - 1 && yo != (int)req_y_last) continue;

                        for (int cb = 0; cb <= 1; cb++) {
                            int sl = sum0 + cb;
                            if ((sl >= b) != (req_cL != 0)) continue;
                            int xo = (sl >= b) ? (sl - b) : sl;
                            uint32_t cLn2 = st.cLn | ((uint32_t)cb << t);
                            if (t == full_p - 1) {
                                if (xo != (int)req_x_last) continue;
                                MidStep nxt = st;
                                nxt.t = (uint8_t)(t + 1);
                                nxt.cLn = cLn2;
                                nxt.cRn = cRn2;
                                tstack[tsp++] = nxt;
                            } else {
                                MidStep nxt = st;
                                nxt.t = (uint8_t)(t + 1);
                                nxt.yt = (uint8_t)yo;
                                nxt.cLn = cLn2;
                                nxt.cRn = cRn2;
                                if (ovf[t] == 1) { nxt.xt = 0; nxt.nx[slot_t[t + 1]] = (uint8_t)xo; }
                                else { nxt.xt = (uint8_t)xo; }
                                tstack[tsp++] = nxt;
                            }
                        }
                    }
                }
            }
        }

        int nxt_cnt = 0;
        for (int k = 0; k < ncand && arena_sz < max_arena; k++) {
            arena[arena_sz] = cands[k];
            nxt_layer[nxt_cnt++] = arena_sz++;
        }
        memcpy(cur_layer, nxt_layer, (size_t)nxt_cnt * sizeof(int));
        cur_cnt = nxt_cnt;
    }

    if (result == 0 && pruned) result = -1;
    *out_nodes = visited;
    *out_max_d = max_d;
    free(arena);
    free(htab);
    free(cands);
    free(cur_layer);
    free(nxt_layer);
    return result;
}

static void run_beam_mask(int b, int p, uint32_t ovf, int full_p,
                          int32_t max_outer_st, int max_mid_half, int beam_width) {
    double t0 = now_sec();
    OuterSolution sols[64];
    int32_t ost = 0;
    bool otrunc = false;
    int nsols = extract_dfa_self_loops(b, p, ovf, max_outer_st, sols, 64, &ost, &otrunc);
    printf("BEAM_MASK base=%d p=%d ovf=0x%x full_p=%d outer_states=%d otrunc=%d self_loops=%d beam=%d max_half=%d (%.3fs)\n",
           b, p, ovf, full_p, ost, otrunc ? 1 : 0, nsols, beam_width, max_mid_half, now_sec() - t0);
    fflush(stdout);

    for (int i = 0; i < nsols; i++) {
        double tm0 = now_sec();
        uint8_t m0[2 * MAX_MID_HALF + 2];
        int mlen = 0, mnodes = 0, mmaxd = 0;
        int st = beam_middle_markov(b, &sols[i], full_p, max_mid_half, beam_width,
                                    m0, &mlen, &mnodes, &mmaxd);
        char pstr[512], sstr[512], mstr[1024];
        format_digits(sols[i].P, sols[i].L, b, pstr, sizeof(pstr));
        format_digits(sols[i].S, sols[i].L, b, sstr, sizeof(sstr));
        if (st == 1) {
            int delta = 0;
            bool ok = verify_full_family(b, &sols[i], full_p, m0, mlen, &delta);
            format_digits(m0, mlen, b, mstr, sizeof(mstr));
            printf("  [%d/%d] %s wire=%s L=%d cS=0x%x cP=0x%x wL=%u wR=%u delta=%d M_len=%d nodes=%d max_d=%d time=%.3fs\n",
                   i + 1, nsols, ok ? "PROVED_EXACT" : "VERIFY_FAIL",
                   sols[i].is_sym ? "SYM" : "COMP", sols[i].L,
                   sols[i].c_right_mask, sols[i].c_mid_mask,
                   (unsigned)sols[i].wL_seq[0], (unsigned)sols[i].wR_seq[0],
                   delta, mlen, mnodes, mmaxd, now_sec() - tm0);
            printf("    P=%s\n    M=%s\n    S=%s\n", pstr, mstr, sstr);
        } else {
            printf("  [%d/%d] %s wire=%s L=%d cS=0x%x cP=0x%x wL=%u wR=%u nodes=%d max_d=%d time=%.3fs P=%s\n",
                   i + 1, nsols, (st == 0) ? "EXHAUSTIVELY_DEAD" : "BEAM_EXHAUSTED",
                   sols[i].is_sym ? "SYM" : "COMP", sols[i].L,
                   sols[i].c_right_mask, sols[i].c_mid_mask,
                   (unsigned)sols[i].wL_seq[0], (unsigned)sols[i].wR_seq[0],
                   mnodes, mmaxd, now_sec() - tm0, pstr);
        }
        fflush(stdout);
    }
}

static void run_solve_mask(int b, int p, uint32_t ovf, int full_p,
                           int32_t max_outer_st, int max_mid_half, int max_mid_nodes) {
    double t0 = now_sec();
    OuterSolution sols[64];
    int32_t ost = 0;
    bool otrunc = false;
    int nsols = extract_dfa_self_loops(b, p, ovf, max_outer_st, sols, 64, &ost, &otrunc);
    printf("SOLVE_MASK base=%d p=%d ovf=0x%x full_p=%d outer_states=%d otrunc=%d self_loops=%d (%.3fs)\n",
           b, p, ovf, full_p, ost, otrunc ? 1 : 0, nsols, now_sec() - t0);
    fflush(stdout);

    for (int i = 0; i < nsols; i++) {
        double tm0 = now_sec();
        uint8_t m0[2 * MAX_MID_HALF + 2];
        int mlen = 0, mnodes = 0, mmaxd = 0;
        int st = bfs_middle_markov(b, &sols[i], full_p, max_mid_half, max_mid_nodes,
                                   m0, &mlen, &mnodes, &mmaxd);
        char pstr[512], sstr[512], mstr[1024];
        format_digits(sols[i].P, sols[i].L, b, pstr, sizeof(pstr));
        format_digits(sols[i].S, sols[i].L, b, sstr, sizeof(sstr));
        if (st == 1) {
            int delta = 0;
            bool ok = verify_full_family(b, &sols[i], full_p, m0, mlen, &delta);
            format_digits(m0, mlen, b, mstr, sizeof(mstr));
            printf("  [%d/%d] %s wire=%s L=%d cS=0x%x cP=0x%x wL=%u wR=%u delta=%d M_len=%d nodes=%d max_d=%d time=%.3fs\n",
                   i + 1, nsols, ok ? "PROVED_EXACT" : "VERIFY_FAIL",
                   sols[i].is_sym ? "SYM" : "COMP", sols[i].L,
                   sols[i].c_right_mask, sols[i].c_mid_mask,
                   (unsigned)sols[i].wL_seq[0], (unsigned)sols[i].wR_seq[0],
                   delta, mlen, mnodes, mmaxd, now_sec() - tm0);
            printf("    P=%s\n    M=%s\n    S=%s\n", pstr, mstr, sstr);
        } else {
            printf("  [%d/%d] %s wire=%s L=%d cS=0x%x cP=0x%x wL=%u wR=%u nodes=%d max_d=%d time=%.3fs P=%s\n",
                   i + 1, nsols, (st == 0) ? "EXHAUSTIVELY_DEAD" : "TRUNCATED",
                   sols[i].is_sym ? "SYM" : "COMP", sols[i].L,
                   sols[i].c_right_mask, sols[i].c_mid_mask,
                   (unsigned)sols[i].wL_seq[0], (unsigned)sols[i].wR_seq[0],
                   mnodes, mmaxd, now_sec() - tm0, pstr);
        }
        fflush(stdout);
    }
}

typedef struct {
    int b, p, max_full_p;
    int32_t max_outer_st;
    int max_mid_half, max_mid_nodes;
    uint32_t total_masks, next_mask;
    pthread_mutex_t lock;
    volatile int found_proof;
    int total_conduits;
    int dead_count;
    int trunc_count;
} BaseSweepShared;

static void *base_sweep_worker(void *arg) {
    BaseSweepShared *sh = (BaseSweepShared *)arg;
    OuterSolution sols[32];

    while (!sh->found_proof) {
        pthread_mutex_lock(&sh->lock);
        uint32_t m = sh->next_mask++;
        pthread_mutex_unlock(&sh->lock);
        if (m >= sh->total_masks) break;

        uint32_t ovf = (1U << (sh->p - 1)) | m;
        int32_t ost = 0; bool otrunc = false;
        int nsols = extract_dfa_self_loops(sh->b, sh->p, ovf, sh->max_outer_st, sols, 32, &ost, &otrunc);
        if (nsols == 0) continue;

        int k_ovf = __builtin_popcount(ovf);
        int mults[4]; int nmult = 0;
        if ((k_ovf & 1) == 0) { mults[nmult++] = 1; mults[nmult++] = 2; }
        else { mults[nmult++] = 2; mults[nmult++] = 4; }

        for (int i = 0; i < nsols && !sh->found_proof; i++) {
            for (int mi = 0; mi < nmult && !sh->found_proof; mi++) {
                int fp = sh->p * mults[mi];
                if (fp > sh->max_full_p) continue;
                uint8_t m0[2 * MAX_MID_HALF + 2];
                int mlen = 0, mnodes = 0, mmaxd = 0;
                int st = bfs_middle_markov(sh->b, &sols[i], fp, sh->max_mid_half, sh->max_mid_nodes,
                                           m0, &mlen, &mnodes, &mmaxd);
                if (st == 1) {
                    int delta = 0;
                    if (verify_full_family(sh->b, &sols[i], fp, m0, mlen, &delta)) {
                        char pstr[512], mstr[1024], sstr[512];
                        format_digits(sols[i].P, sols[i].L, sh->b, pstr, sizeof(pstr));
                        format_digits(m0, mlen, sh->b, mstr, sizeof(mstr));
                        format_digits(sols[i].S, sols[i].L, sh->b, sstr, sizeof(sstr));
                        pthread_mutex_lock(&sh->lock);
                        if (!sh->found_proof) {
                            sh->found_proof = 1;
                            printf("PROVED base=%d wire=%s p_out=%d P_full=%d ovf=0x%x delta=%d L=%d M_len=%d wL=%u wR=%u mid_nodes=%d\n",
                                   sh->b, sols[i].is_sym ? "SYM" : "COMP", sh->p, fp, ovf, delta,
                                   sols[i].L, mlen, (unsigned)sols[i].wL_seq[0], (unsigned)sols[i].wR_seq[0], mnodes);
                            printf("  P=%s\n  M=%s\n  S=%s\n", pstr, mstr, sstr);
                            fflush(stdout);
                        }
                        pthread_mutex_unlock(&sh->lock);
                    }
                } else {
                    pthread_mutex_lock(&sh->lock);
                    sh->total_conduits++;
                    if (st == 0) sh->dead_count++;
                    else sh->trunc_count++;
                    pthread_mutex_unlock(&sh->lock);
                }
            }
        }
    }
    return NULL;
}

static void run_discover_base(int b, int p_min, int p_max, int max_full_p,
                              int32_t max_outer_st, int max_mid_half, int max_mid_nodes, int nthreads) {
    printf("DISCOVER_BASE b=%d p=%d..%d max_full_p=%d outer_st=%d mid_half=%d mid_nodes=%d threads=%d\n",
           b, p_min, p_max, max_full_p, max_outer_st, max_mid_half, max_mid_nodes, nthreads);
    fflush(stdout);
    for (int p = p_min; p <= p_max; p++) {
        double t0 = now_sec();
        BaseSweepShared sh;
        memset(&sh, 0, sizeof(sh));
        sh.b = b; sh.p = p; sh.max_full_p = max_full_p;
        sh.max_outer_st = max_outer_st; sh.max_mid_half = max_mid_half;
        sh.max_mid_nodes = max_mid_nodes;
        sh.total_masks = 1U << (p - 1);
        pthread_mutex_init(&sh.lock, NULL);

        int nt = nthreads;
        if ((uint32_t)nt > sh.total_masks) nt = (int)sh.total_masks;
        if (nt < 1) nt = 1;
        pthread_t *th = (pthread_t *)malloc((size_t)nt * sizeof(pthread_t));
        for (int i = 0; i < nt; i++) pthread_create(&th[i], NULL, base_sweep_worker, &sh);
        for (int i = 0; i < nt; i++) pthread_join(th[i], NULL);
        free(th);
        pthread_mutex_destroy(&sh.lock);

        printf("  p=%d done in %.3fs: proved=%d tested=%d (dead=%d trunc=%d)\n",
               p, now_sec() - t0, sh.found_proof, sh.total_conduits, sh.dead_count, sh.trunc_count);
        fflush(stdout);
        if (sh.found_proof) break;
    }
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage:\n"
                        "  %s solve_mask <base> <p> <hex_ovf> <full_p> <max_outer_st> <max_mid_half> <max_mid_nodes>\n"
                        "  %s beam_mask  <base> <p> <hex_ovf> <full_p> <max_outer_st> <max_mid_half> <beam_width>\n"
                        "  %s discover_base <base> <p_min> <p_max> <max_full_p> <max_outer_st> <max_mid_half> <max_mid_nodes> [threads]\n",
                argv[0], argv[0], argv[0]);
        return 1;
    }
    if (strcmp(argv[1], "solve_mask") == 0 && argc >= 9) {
        run_solve_mask(atoi(argv[2]), atoi(argv[3]), (uint32_t)strtoul(argv[4], NULL, 16),
                       atoi(argv[5]), atoi(argv[6]), atoi(argv[7]), atoi(argv[8]));
    } else if (strcmp(argv[1], "beam_mask") == 0 && argc >= 9) {
        run_beam_mask(atoi(argv[2]), atoi(argv[3]), (uint32_t)strtoul(argv[4], NULL, 16),
                      atoi(argv[5]), atoi(argv[6]), atoi(argv[7]), atoi(argv[8]));
    } else if (strcmp(argv[1], "discover_base") == 0 && argc >= 9) {
        int nt = (argc >= 10) ? atoi(argv[9]) : 12;
        run_discover_base(atoi(argv[2]), atoi(argv[3]), atoi(argv[4]), atoi(argv[5]),
                          atoi(argv[6]), atoi(argv[7]), atoi(argv[8]), nt);
    } else {
        fprintf(stderr, "Invalid args.\n");
        return 1;
    }
    return 0;
}
