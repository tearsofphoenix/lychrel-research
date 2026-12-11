/*
 * Exact Finite-State Automaton (DFA) & Tarjan SCC Prover for Lychrel Outer Conduits
 *
 * Mathematical Basis:
 *   For any base b >= 2, period p >= 2, and overflow schedule ovf_mask (with bit p-1 = 1),
 *   the outside-in outer-block constraint system is an EXACT finite-state transition graph
 *   G(b, p, ovf_mask) over states s = (a_sh[0..k-1], cS_mask, cP_mask), starting at
 *   s_root = ((1,...,1), cS=0, cP=ovf_mask).
 *
 *   Each directed edge u --(a0, b0)--> v represents appending prefix digit a0 and reversed
 *   suffix digit b0 such that all p reverse-and-add steps maintain the exact overflow schedule.
 *
 *   Theorem (Exact Automaton Dichotomy):
 *     - Every growing periodic outer block P * U^n ... V^n * S of ANY wire width k = |U| = |V| >= 1
 *       (and indeed ANY infinite outer-block trajectory) corresponds to a directed path from
 *       s_root to a directed cycle (non-trivial Strongly Connected Component) in G(b, p, ovf_mask).
 *     - Conversely, if G(b, p, ovf_mask) has ZERO non-trivial SCCs (i.e. is a finite DAG),
 *       then NO growing periodic family of period p and overflow schedule ovf_mask exists for
 *       ANY outer length L >= 1 and ANY wire width k >= 1 (zero depth limit, zero truncation).
 *
 * Build:
 *   clang -O3 -pthread dfa_scc_prover.c -o dfa_scc_prover
 *
 * Usage:
 *   ./dfa_scc_prover inspect <base> <p> <hex_ovf_mask> <max_states>
 *   ./dfa_scc_prover sweep <base> <p_min> <p_max> <max_states_per_mask> [threads]
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <pthread.h>
#include <time.h>

#define MAX_P 24

static const char ALPHA[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz@#";

static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

typedef struct {
    uint8_t a_sh[MAX_P];
    uint32_t cS_mask;
    uint32_t cP_mask;
} StateKey;

typedef struct {
    int32_t to;
    uint8_t a0;
    uint8_t b0;
    int32_t next; /* linked list of outgoing edges from u */
} Edge;

typedef struct {
    uint8_t t;
    uint8_t at;
    uint8_t bt;
    uint32_t cPn;
    uint32_t cSn;
    uint8_t na[MAX_P];
} StepState;

static inline uint64_t hash_state(const StateKey *st, int k) {
    uint64_t h = 14695981039346656037ULL;
    h ^= (uint64_t)st->cS_mask; h *= 1099511628211ULL;
    h ^= (uint64_t)st->cP_mask; h *= 1099511628211ULL;
    for (int i = 0; i < k; i++) {
        h ^= (uint64_t)st->a_sh[i];
        h *= 1099511628211ULL;
    }
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 33;
    return h;
}

static inline bool state_eq(const StateKey *x, const StateKey *y, int k) {
    if (x->cS_mask != y->cS_mask || x->cP_mask != y->cP_mask) return false;
    for (int i = 0; i < k; i++) {
        if (x->a_sh[i] != y->a_sh[i]) return false;
    }
    return true;
}

typedef struct {
    /* State pool */
    StateKey *states;
    int32_t *head;      /* adjacency list head per state */
    int32_t *parent;    /* BFS parent state */
    uint8_t *par_a0;
    uint8_t *par_b0;
    int32_t *depth;
    int32_t n_states;
    int32_t state_cap;

    /* Edge pool */
    Edge *edges;
    int32_t n_edges;
    int32_t edge_cap;

    /* Open-addressing hash table with generation counter */
    int32_t *ht_idx;
    uint32_t *ht_gen;
    size_t ht_cap;
    uint32_t cur_gen;

    /* Tarjan buffers */
    int32_t *dfn;
    int32_t *low;
    int32_t *tarjan_st;
    uint8_t *on_st;
    int32_t *scc_id;
    int32_t *scc_size;
    int32_t *dfs_u;
    int32_t *dfs_e;
    int32_t tarjan_cap;
} GraphWork;

static void gw_init(GraphWork *gw, int32_t init_states, int32_t init_edges, size_t init_ht) {
    memset(gw, 0, sizeof(*gw));
    gw->state_cap = init_states;
    gw->states = (StateKey *)malloc((size_t)init_states * sizeof(StateKey));
    gw->head   = (int32_t *)malloc((size_t)init_states * sizeof(int32_t));
    gw->parent = (int32_t *)malloc((size_t)init_states * sizeof(int32_t));
    gw->par_a0 = (uint8_t *)malloc((size_t)init_states * sizeof(uint8_t));
    gw->par_b0 = (uint8_t *)malloc((size_t)init_states * sizeof(uint8_t));
    gw->depth  = (int32_t *)malloc((size_t)init_states * sizeof(int32_t));

    gw->edge_cap = init_edges;
    gw->edges = (Edge *)malloc((size_t)init_edges * sizeof(Edge));

    gw->ht_cap = init_ht;
    gw->ht_idx = (int32_t *)malloc(init_ht * sizeof(int32_t));
    gw->ht_gen = (uint32_t *)calloc(init_ht, sizeof(uint32_t));
    gw->cur_gen = 1;

    gw->tarjan_cap = init_states;
    gw->dfn       = (int32_t *)malloc((size_t)init_states * sizeof(int32_t));
    gw->low       = (int32_t *)malloc((size_t)init_states * sizeof(int32_t));
    gw->tarjan_st = (int32_t *)malloc((size_t)init_states * sizeof(int32_t));
    gw->on_st     = (uint8_t *)malloc((size_t)init_states * sizeof(uint8_t));
    gw->scc_id    = (int32_t *)malloc((size_t)init_states * sizeof(int32_t));
    gw->scc_size  = (int32_t *)malloc((size_t)init_states * sizeof(int32_t));
    gw->dfs_u     = (int32_t *)malloc((size_t)init_states * sizeof(int32_t));
    gw->dfs_e     = (int32_t *)malloc((size_t)init_states * sizeof(int32_t));
}

static void gw_free(GraphWork *gw) {
    free(gw->states); free(gw->head); free(gw->parent);
    free(gw->par_a0); free(gw->par_b0); free(gw->depth);
    free(gw->edges); free(gw->ht_idx); free(gw->ht_gen);
    free(gw->dfn); free(gw->low); free(gw->tarjan_st); free(gw->on_st);
    free(gw->scc_id); free(gw->scc_size); free(gw->dfs_u); free(gw->dfs_e);
}

static void gw_reset(GraphWork *gw) {
    gw->n_states = 0;
    gw->n_edges = 0;
    gw->cur_gen++;
    if (gw->cur_gen == 0) {
        memset(gw->ht_gen, 0, gw->ht_cap * sizeof(uint32_t));
        gw->cur_gen = 1;
    }
}

static void gw_rehash(GraphWork *gw, int k, size_t new_cap) {
    free(gw->ht_idx);
    free(gw->ht_gen);
    gw->ht_cap = new_cap;
    gw->ht_idx = (int32_t *)malloc(new_cap * sizeof(int32_t));
    gw->ht_gen = (uint32_t *)calloc(new_cap, sizeof(uint32_t));
    gw->cur_gen = 1;
    size_t mask = new_cap - 1;
    for (int32_t i = 0; i < gw->n_states; i++) {
        size_t pos = (size_t)hash_state(&gw->states[i], k) & mask;
        while (gw->ht_gen[pos] == 1) pos = (pos + 1) & mask;
        gw->ht_gen[pos] = 1;
        gw->ht_idx[pos] = i;
    }
}

static int32_t gw_get_or_add(GraphWork *gw, const StateKey *st, int k, int32_t par, uint8_t a0, uint8_t b0, int32_t dep, bool *is_new) {
    if ((size_t)(gw->n_states + 1) * 2 >= gw->ht_cap) {
        gw_rehash(gw, k, gw->ht_cap * 2);
    }
    size_t mask = gw->ht_cap - 1;
    size_t pos = (size_t)hash_state(st, k) & mask;
    uint32_t g = gw->cur_gen;
    while (gw->ht_gen[pos] == g) {
        int32_t id = gw->ht_idx[pos];
        if (state_eq(&gw->states[id], st, k)) {
            *is_new = false;
            return id;
        }
        pos = (pos + 1) & mask;
    }
    if (gw->n_states >= gw->state_cap) {
        int32_t ncap = gw->state_cap * 2;
        gw->states = (StateKey *)realloc(gw->states, (size_t)ncap * sizeof(StateKey));
        gw->head   = (int32_t *)realloc(gw->head,   (size_t)ncap * sizeof(int32_t));
        gw->parent = (int32_t *)realloc(gw->parent, (size_t)ncap * sizeof(int32_t));
        gw->par_a0 = (uint8_t *)realloc(gw->par_a0, (size_t)ncap * sizeof(uint8_t));
        gw->par_b0 = (uint8_t *)realloc(gw->par_b0, (size_t)ncap * sizeof(uint8_t));
        gw->depth  = (int32_t *)realloc(gw->depth,  (size_t)ncap * sizeof(int32_t));
        gw->state_cap = ncap;
    }
    int32_t id = gw->n_states++;
    gw->states[id] = *st;
    gw->head[id] = -1;
    gw->parent[id] = par;
    gw->par_a0[id] = a0;
    gw->par_b0[id] = b0;
    gw->depth[id] = dep;
    gw->ht_gen[pos] = g;
    gw->ht_idx[pos] = id;
    *is_new = true;
    return id;
}

static void gw_add_edge(GraphWork *gw, int32_t u, int32_t v, uint8_t a0, uint8_t b0) {
    if (gw->n_edges >= gw->edge_cap) {
        int32_t ncap = gw->edge_cap * 2;
        gw->edges = (Edge *)realloc(gw->edges, (size_t)ncap * sizeof(Edge));
        gw->edge_cap = ncap;
    }
    int32_t ei = gw->n_edges++;
    gw->edges[ei].to = v;
    gw->edges[ei].a0 = a0;
    gw->edges[ei].b0 = b0;
    gw->edges[ei].next = gw->head[u];
    gw->head[u] = ei;
}

typedef struct {
    int32_t n_states;
    int32_t n_edges;
    int32_t max_depth;
    int32_t n_sccs;
    int32_t n_nontrivial_sccs;
    int32_t max_scc_size;
    int32_t self_loops;
    int32_t comp_self_loops;
    int32_t sym_self_loops;
    int32_t nonpal_nontrivial_sccs;
    bool truncated;
} GraphStats;

static void gw_ensure_tarjan(GraphWork *gw, int32_t n) {
    if (n <= gw->tarjan_cap) return;
    int32_t ncap = gw->tarjan_cap;
    while (ncap < n) ncap *= 2;
    gw->dfn       = (int32_t *)realloc(gw->dfn,       (size_t)ncap * sizeof(int32_t));
    gw->low       = (int32_t *)realloc(gw->low,       (size_t)ncap * sizeof(int32_t));
    gw->tarjan_st = (int32_t *)realloc(gw->tarjan_st, (size_t)ncap * sizeof(int32_t));
    gw->on_st     = (uint8_t *)realloc(gw->on_st,     (size_t)ncap * sizeof(uint8_t));
    gw->scc_id    = (int32_t *)realloc(gw->scc_id,    (size_t)ncap * sizeof(int32_t));
    gw->scc_size  = (int32_t *)realloc(gw->scc_size,  (size_t)ncap * sizeof(int32_t));
    gw->dfs_u     = (int32_t *)realloc(gw->dfs_u,     (size_t)ncap * sizeof(int32_t));
    gw->dfs_e     = (int32_t *)realloc(gw->dfs_e,     (size_t)ncap * sizeof(int32_t));
    gw->tarjan_cap = ncap;
}

/* Build exact reachable DFA and run iterative Tarjan SCC */
static GraphStats analyze_mask(
    GraphWork *gw, int b, int p, uint32_t ovf_mask, int32_t max_states
) {
    gw_reset(gw);
    GraphStats gs;
    memset(&gs, 0, sizeof(gs));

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

    StateKey root;
    memset(&root, 0, sizeof(root));
    for (int s = 0; s < k; s++) root.a_sh[s] = 1;
    root.cS_mask = 0;
    root.cP_mask = ovf_mask;

    bool is_new = false;
    gw_get_or_add(gw, &root, k, -1, 0, 0, 0, &is_new);

    StepState tstack[128];
    int32_t qh = 0;

    while (qh < gw->n_states) {
        int32_t u = qh++;
        StateKey cur = gw->states[u];
        int32_t cur_dep = gw->depth[u];
        if (cur_dep > gs.max_depth) gs.max_depth = cur_dep;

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
                    StateKey nxt;
                    memset(&nxt, 0, sizeof(nxt));
                    memcpy(nxt.a_sh, st.na, (size_t)k);
                    nxt.cS_mask = st.cSn;
                    nxt.cP_mask = st.cPn;

                    bool added = false;
                    if (gw->n_states >= max_states) {
                        /* Check if state already exists without adding */
                        size_t mask = gw->ht_cap - 1;
                        size_t pos = (size_t)hash_state(&nxt, k) & mask;
                        int32_t found_id = -1;
                        while (gw->ht_gen[pos] == gw->cur_gen) {
                            int32_t id = gw->ht_idx[pos];
                            if (state_eq(&gw->states[id], &nxt, k)) { found_id = id; break; }
                            pos = (pos + 1) & mask;
                        }
                        if (found_id < 0) {
                            gs.truncated = true;
                            goto done_bfs;
                        }
                        gw_add_edge(gw, u, found_id, a0, (uint8_t)b0);
                    } else {
                        int32_t v = gw_get_or_add(gw, &nxt, k, u, a0, (uint8_t)b0, cur_dep + 1, &added);
                        gw_add_edge(gw, u, v, a0, (uint8_t)b0);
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
                    if (is_ovf) {
                        nxt.at = 0;
                        nxt.na[next_slot[t]] = (uint8_t)ao;
                    } else {
                        nxt.at = (uint8_t)ao;
                    }
                    tstack[tsp++] = nxt;
                }
            }
        }
    }

done_bfs:
    gs.n_states = gw->n_states;
    gs.n_edges = gw->n_edges;

    /* Run iterative Tarjan SCC */
    int32_t n = gw->n_states;
    gw_ensure_tarjan(gw, n);
    for (int32_t i = 0; i < n; i++) {
        gw->dfn[i] = 0;
        gw->low[i] = 0;
        gw->on_st[i] = 0;
        gw->scc_id[i] = -1;
        gw->scc_size[i] = 0;
    }
    int32_t timer = 0, tsp = 0, n_sccs = 0;

    for (int32_t start = 0; start < n; start++) {
        if (gw->dfn[start] != 0) continue;
        int32_t dsp = 0;
        gw->dfn[start] = gw->low[start] = ++timer;
        gw->tarjan_st[tsp++] = start;
        gw->on_st[start] = 1;
        gw->dfs_u[dsp] = start;
        gw->dfs_e[dsp] = gw->head[start];
        dsp++;

        while (dsp > 0) {
            int32_t u = gw->dfs_u[dsp - 1];
            int32_t e = gw->dfs_e[dsp - 1];
            if (e != -1) {
                gw->dfs_e[dsp - 1] = gw->edges[e].next;
                int32_t v = gw->edges[e].to;
                if (gw->dfn[v] == 0) {
                    gw->dfn[v] = gw->low[v] = ++timer;
                    gw->tarjan_st[tsp++] = v;
                    gw->on_st[v] = 1;
                    gw->dfs_u[dsp] = v;
                    gw->dfs_e[dsp] = gw->head[v];
                    dsp++;
                } else if (gw->on_st[v]) {
                    if (gw->dfn[v] < gw->low[u]) gw->low[u] = gw->dfn[v];
                }
            } else {
                dsp--;
                if (dsp > 0) {
                    int32_t pu = gw->dfs_u[dsp - 1];
                    if (gw->low[u] < gw->low[pu]) gw->low[pu] = gw->low[u];
                }
                if (gw->low[u] == gw->dfn[u]) {
                    int32_t sid = n_sccs++;
                    int32_t sz = 0;
                    while (1) {
                        int32_t x = gw->tarjan_st[--tsp];
                        gw->on_st[x] = 0;
                        gw->scc_id[x] = sid;
                        sz++;
                        if (x == u) break;
                    }
                    gw->scc_size[sid] = sz;
                }
            }
        }
    }

    gs.n_sccs = n_sccs;

    /* Classify SCCs and self-loops */
    uint8_t *scc_has_loop = (uint8_t *)calloc((size_t)(n_sccs + 1), 1);
    uint8_t *scc_has_nonpal_edge = (uint8_t *)calloc((size_t)(n_sccs + 1), 1);
    uint32_t full_mask = (1U << p) - 1U;

    for (int32_t u = 0; u < n; u++) {
        int32_t su = gw->scc_id[u];
        for (int32_t e = gw->head[u]; e != -1; e = gw->edges[e].next) {
            int32_t v = gw->edges[e].to;
            if (v == u) {
                scc_has_loop[su] = 1;
                gs.self_loops++;
                if ((gw->states[u].cP_mask ^ gw->states[u].cS_mask) == full_mask) gs.comp_self_loops++;
                if (gw->states[u].cP_mask == gw->states[u].cS_mask) gs.sym_self_loops++;
            }
            if (gw->scc_id[v] == su && gw->edges[e].a0 != gw->edges[e].b0) {
                scc_has_nonpal_edge[su] = 1;
            }
        }
    }

    for (int32_t sid = 0; sid < n_sccs; sid++) {
        if (gw->scc_size[sid] > 1 || scc_has_loop[sid]) {
            gs.n_nontrivial_sccs++;
            if (gw->scc_size[sid] > gs.max_scc_size) gs.max_scc_size = gw->scc_size[sid];
            if (scc_has_nonpal_edge[sid]) gs.nonpal_nontrivial_sccs++;
        }
    }
    free(scc_has_loop);
    free(scc_has_nonpal_edge);
    return gs;
}

static void print_path_to_node(const GraphWork *gw, int32_t target, int b) {
    int32_t d = gw->depth[target];
    uint8_t *P = (uint8_t *)malloc((size_t)(d + 1));
    uint8_t *Srev = (uint8_t *)malloc((size_t)(d + 1));
    int32_t cur = target;
    for (int32_t i = d - 1; i >= 0; i--) {
        P[i] = gw->par_a0[cur];
        Srev[i] = gw->par_b0[cur];
        cur = gw->parent[cur];
    }
    bool nonpal = false;
    for (int32_t i = 0; i < d; i++) if (P[i] != Srev[i]) { nonpal = true; break; }
    printf("    Path len=%d nonpal=%d P=", d, nonpal ? 1 : 0);
    for (int32_t i = 0; i < d; i++) putchar(b <= 36 ? ALPHA[P[i]] : '?');
    printf(" S=");
    for (int32_t i = d - 1; i >= 0; i--) putchar(b <= 36 ? ALPHA[Srev[i]] : '?');
    printf("\n");
    free(P);
    free(Srev);
}

static void run_inspect(int b, int p, uint32_t ovf_mask, int32_t max_states) {
    double t0 = now_sec();
    GraphWork gw;
    gw_init(&gw, 65536, 131072, 131072);
    GraphStats gs = analyze_mask(&gw, b, p, ovf_mask, max_states);
    double dt = now_sec() - t0;

    int k = __builtin_popcount(ovf_mask);
    printf("INSPECT base=%d p=%d ovf=0x%x (k=%d) states=%d edges=%d max_depth=%d trunc=%d time=%.4fs\n",
           b, p, ovf_mask, k, gs.n_states, gs.n_edges, gs.max_depth, gs.truncated ? 1 : 0, dt);
    printf("  SCCs=%d nontrivial_SCCs=%d max_SCC_size=%d self_loops=%d (comp=%d sym=%d) nonpal_SCCs=%d\n",
           gs.n_sccs, gs.n_nontrivial_sccs, gs.max_scc_size,
           gs.self_loops, gs.comp_self_loops, gs.sym_self_loops, gs.nonpal_nontrivial_sccs);

    if (gs.n_nontrivial_sccs == 0 && !gs.truncated) {
        printf("  VERDICT: EXACT_FINITE_DAG_REFUTED (ZERO cycles of ANY wire width k >= 1!)\n");
        gw_free(&gw);
        return;
    }

    /* Inspect each non-trivial SCC: find shortest cycle via BFS inside SCC */
    int32_t n = gw.n_states;
    uint8_t *scc_printed = (uint8_t *)calloc((size_t)(gs.n_sccs + 1), 1);
    int32_t *bfs_q = (int32_t *)malloc((size_t)(n + 1) * sizeof(int32_t));
    int32_t *bfs_par = (int32_t *)malloc((size_t)(n + 1) * sizeof(int32_t));
    uint8_t *bfs_a = (uint8_t *)malloc((size_t)(n + 1));
    uint8_t *bfs_b = (uint8_t *)malloc((size_t)(n + 1));
    int32_t *bfs_vis = (int32_t *)calloc((size_t)(n + 1), sizeof(int32_t));
    int32_t vis_tok = 0;

    int shown = 0;
    for (int32_t u = 0; u < n && shown < 20; u++) {
        int32_t sid = gw.scc_id[u];
        if (scc_printed[sid]) continue;
        bool has_self = false;
        for (int32_t e = gw.head[u]; e != -1; e = gw.edges[e].next) {
            if (gw.edges[e].to == u) { has_self = true; break; }
        }
        if (gw.scc_size[sid] <= 1 && !has_self) continue;
        scc_printed[sid] = 1;
        shown++;

        /* Count internal edges & check palindromic property inside SCC */
        int32_t int_edges = 0, nonpal_edges = 0;
        int32_t entry = u; /* u is minimal index => minimal BFS depth in this SCC! */
        for (int32_t x = 0; x < n; x++) {
            if (gw.scc_id[x] != sid) continue;
            for (int32_t e = gw.head[x]; e != -1; e = gw.edges[e].next) {
                if (gw.scc_id[gw.edges[e].to] == sid) {
                    int_edges++;
                    if (gw.edges[e].a0 != gw.edges[e].b0) nonpal_edges++;
                }
            }
        }
        printf("  [SCC #%d] size=%d internal_edges=%d nonpal_edges=%d entry_node=%d entry_depth=%d\n",
               sid, gw.scc_size[sid], int_edges, nonpal_edges, entry, gw.depth[entry]);
        printf("    Entry state: cS=0x%x cP=0x%x a_sh=(", gw.states[entry].cS_mask, gw.states[entry].cP_mask);
        for (int s = 0; s < k; s++) printf("%s%u", s ? "," : "", (unsigned)gw.states[entry].a_sh[s]);
        printf(")\n");
        print_path_to_node(&gw, entry, b);

        /* Shortest cycle from entry back to entry inside SCC */
        vis_tok++;
        int32_t qh = 0, qt = 0;
        int32_t cyc_end = -1;
        uint8_t cyc_last_a = 0, cyc_last_b = 0;
        for (int32_t e = gw.head[entry]; e != -1; e = gw.edges[e].next) {
            int32_t v = gw.edges[e].to;
            if (gw.scc_id[v] != sid) continue;
            if (v == entry) {
                cyc_end = entry;
                cyc_last_a = gw.edges[e].a0;
                cyc_last_b = gw.edges[e].b0;
                break;
            }
            if (bfs_vis[v] != vis_tok) {
                bfs_vis[v] = vis_tok;
                bfs_par[v] = entry;
                bfs_a[v] = gw.edges[e].a0;
                bfs_b[v] = gw.edges[e].b0;
                bfs_q[qt++] = v;
            }
        }
        int32_t hit_from = -1;
        if (cyc_end == entry) {
            printf("    Shortest cycle k=1 (SELF-LOOP): U=%c V=%c\n",
                   ALPHA[cyc_last_a], ALPHA[cyc_last_b]);
        } else {
            while (qh < qt && hit_from < 0) {
                int32_t x = bfs_q[qh++];
                for (int32_t e = gw.head[x]; e != -1; e = gw.edges[e].next) {
                    int32_t v = gw.edges[e].to;
                    if (gw.scc_id[v] != sid) continue;
                    if (v == entry) {
                        hit_from = x;
                        cyc_last_a = gw.edges[e].a0;
                        cyc_last_b = gw.edges[e].b0;
                        break;
                    }
                    if (bfs_vis[v] != vis_tok) {
                        bfs_vis[v] = vis_tok;
                        bfs_par[v] = x;
                        bfs_a[v] = gw.edges[e].a0;
                        bfs_b[v] = gw.edges[e].b0;
                        bfs_q[qt++] = v;
                    }
                }
            }
            if (hit_from >= 0) {
                uint8_t U[512], Vrev[512];
                int clen = 0;
                U[clen] = cyc_last_a;
                Vrev[clen] = cyc_last_b;
                clen++;
                int32_t cur = hit_from;
                while (cur != entry && clen < 511) {
                    U[clen] = bfs_a[cur];
                    Vrev[clen] = bfs_b[cur];
                    clen++;
                    cur = bfs_par[cur];
                }
                printf("    Shortest cycle from entry k=%d: U=", clen);
                for (int i = clen - 1; i >= 0; i--) putchar(b <= 36 ? ALPHA[U[i]] : '?');
                printf(" V=");
                for (int i = 0; i < clen; i++) putchar(b <= 36 ? ALPHA[Vrev[i]] : '?');
                printf("\n");
            }
        }

        /* Compute exact SCC girth (min cycle length over ALL nodes in SCC) + topological entropy */
        if (gw.scc_size[sid] > 1 && gw.scc_size[sid] <= 5000) {
            int32_t ssz = gw.scc_size[sid];
            int32_t *members = (int32_t *)malloc((size_t)ssz * sizeof(int32_t));
            int32_t *loc_id = (int32_t *)malloc((size_t)n * sizeof(int32_t));
            int32_t mcnt = 0;
            for (int32_t x = 0; x < n; x++) {
                if (gw.scc_id[x] == sid) { loc_id[x] = mcnt; members[mcnt++] = x; }
                else loc_id[x] = -1;
            }
            int32_t *dist = (int32_t *)malloc((size_t)ssz * sizeof(int32_t));
            int32_t *lq = (int32_t *)malloc((size_t)ssz * sizeof(int32_t));
            int32_t girth = 1000000000;
            int32_t girth_root = -1;
            for (int32_t mi = 0; mi < ssz; mi++) {
                int32_t src = members[mi];
                for (int32_t j = 0; j < ssz; j++) dist[j] = -1;
                int32_t h = 0, t = 0;
                for (int32_t e = gw.head[src]; e != -1; e = gw.edges[e].next) {
                    int32_t v = gw.edges[e].to;
                    int32_t lv = loc_id[v];
                    if (lv < 0) continue;
                    if (v == src) { girth = 1; girth_root = src; break; }
                    if (dist[lv] == -1) { dist[lv] = 1; lq[t++] = lv; }
                }
                if (girth == 1) break;
                while (h < t) {
                    int32_t lx = lq[h++];
                    int32_t dx = dist[lx];
                    if (dx + 1 >= girth) break;
                    int32_t gx = members[lx];
                    for (int32_t e = gw.head[gx]; e != -1; e = gw.edges[e].next) {
                        int32_t v = gw.edges[e].to;
                        int32_t lv = loc_id[v];
                        if (lv < 0) continue;
                        if (v == src) { girth = dx + 1; girth_root = src; h = t; break; }
                        if (dist[lv] == -1) { dist[lv] = dx + 1; lq[t++] = lv; }
                    }
                }
            }
            /* Power iteration for spectral radius lambda_max (topological entropy = log2(lambda_max)) */
            double *vec = (double *)malloc((size_t)ssz * sizeof(double));
            double *nvec = (double *)malloc((size_t)ssz * sizeof(double));
            for (int32_t j = 0; j < ssz; j++) vec[j] = 1.0 / (double)ssz;
            double lam = 1.0;
            for (int it = 0; it < 200; it++) {
                for (int32_t j = 0; j < ssz; j++) nvec[j] = 0.0;
                for (int32_t j = 0; j < ssz; j++) {
                    int32_t gx = members[j];
                    for (int32_t e = gw.head[gx]; e != -1; e = gw.edges[e].next) {
                        int32_t lv = loc_id[gw.edges[e].to];
                        if (lv >= 0) nvec[lv] += vec[j];
                    }
                }
                double s = 0.0;
                for (int32_t j = 0; j < ssz; j++) s += nvec[j];
                if (s <= 0.0) { lam = 0.0; break; }
                lam = s;
                for (int32_t j = 0; j < ssz; j++) vec[j] = nvec[j] / s;
            }
            printf("    Exact SCC girth (min wire width k_min)=%d (at node %d, depth %d), lambda_max=%.6f\n",
                   girth, girth_root, girth_root >= 0 ? gw.depth[girth_root] : -1, lam);
            free(members); free(loc_id); free(dist); free(lq); free(vec); free(nvec);
        }
    }

    free(scc_printed);
    free(bfs_q); free(bfs_par); free(bfs_a); free(bfs_b); free(bfs_vis);
    gw_free(&gw);
}

typedef struct {
    int b, p;
    int32_t max_states;
    uint32_t total_masks;
    uint32_t next_mask;
    pthread_mutex_t lock;

    uint64_t total_states;
    uint64_t total_edges;
    int32_t max_states_seen;
    int32_t max_depth_seen;
    uint32_t dag_refuted;
    uint32_t cyclic_masks;
    uint32_t trunc_masks;
    uint32_t comp_self_masks;
    uint32_t sym_self_masks;
    uint32_t multi_wire_only_masks;
} SweepShared;

static void *sweep_worker(void *arg) {
    SweepShared *sh = (SweepShared *)arg;
    GraphWork gw;
    gw_init(&gw, 4096, 8192, 8192);

    while (1) {
        pthread_mutex_lock(&sh->lock);
        uint32_t ms = sh->next_mask;
        uint32_t chunk = (sh->total_masks > 2048) ? 128 : 1;
        uint32_t me = ms + chunk;
        if (me > sh->total_masks) me = sh->total_masks;
        sh->next_mask = me;
        pthread_mutex_unlock(&sh->lock);
        if (ms >= sh->total_masks) break;

        uint64_t l_states = 0, l_edges = 0;
        int32_t l_max_s = 0, l_max_d = 0;
        uint32_t l_dag = 0, l_cyc = 0, l_tr = 0, l_comp = 0, l_sym = 0, l_multi = 0;

        for (uint32_t m = ms; m < me; m++) {
            uint32_t ovf = (1U << (sh->p - 1)) | m;
            GraphStats gs = analyze_mask(&gw, sh->b, sh->p, ovf, sh->max_states);
            l_states += (uint64_t)gs.n_states;
            l_edges  += (uint64_t)gs.n_edges;
            if (gs.n_states > l_max_s) l_max_s = gs.n_states;
            if (gs.max_depth > l_max_d) l_max_d = gs.max_depth;

            if (gs.truncated) {
                l_tr++;
                pthread_mutex_lock(&sh->lock);
                printf("  [TRUNC] base=%d p=%d ovf=0x%x states=%d edges=%d sccs=%d nontrivial=%d\n",
                       sh->b, sh->p, ovf, gs.n_states, gs.n_edges, gs.n_sccs, gs.n_nontrivial_sccs);
                fflush(stdout);
                pthread_mutex_unlock(&sh->lock);
            } else if (gs.n_nontrivial_sccs == 0) {
                l_dag++;
            } else {
                l_cyc++;
                if (gs.comp_self_loops > 0) l_comp++;
                if (gs.sym_self_loops > 0) l_sym++;
                if (gs.comp_self_loops == 0 && gs.sym_self_loops == 0) l_multi++;
                pthread_mutex_lock(&sh->lock);
                printf("  [CYCLE] base=%d p=%d ovf=0x%x states=%d edges=%d nontrivial_SCC=%d max_SCC=%d self=%d(comp=%d,sym=%d) nonpal_SCC=%d\n",
                       sh->b, sh->p, ovf, gs.n_states, gs.n_edges, gs.n_nontrivial_sccs,
                       gs.max_scc_size, gs.self_loops, gs.comp_self_loops, gs.sym_self_loops,
                       gs.nonpal_nontrivial_sccs);
                fflush(stdout);
                pthread_mutex_unlock(&sh->lock);
            }
        }

        pthread_mutex_lock(&sh->lock);
        sh->total_states += l_states;
        sh->total_edges += l_edges;
        if (l_max_s > sh->max_states_seen) sh->max_states_seen = l_max_s;
        if (l_max_d > sh->max_depth_seen) sh->max_depth_seen = l_max_d;
        sh->dag_refuted += l_dag;
        sh->cyclic_masks += l_cyc;
        sh->trunc_masks += l_tr;
        sh->comp_self_masks += l_comp;
        sh->sym_self_masks += l_sym;
        sh->multi_wire_only_masks += l_multi;
        pthread_mutex_unlock(&sh->lock);
    }

    gw_free(&gw);
    return NULL;
}

static void run_sweep(int b, int p_min, int p_max, int32_t max_states, int nthreads) {
    printf("DFA_SWEEP_HEADER base=%d p=%d..%d max_states=%d threads=%d\n",
           b, p_min, p_max, max_states, nthreads);
    fflush(stdout);

    for (int p = p_min; p <= p_max; p++) {
        double t0 = now_sec();
        SweepShared sh;
        memset(&sh, 0, sizeof(sh));
        sh.b = b;
        sh.p = p;
        sh.max_states = max_states;
        sh.total_masks = 1U << (p - 1);
        pthread_mutex_init(&sh.lock, NULL);

        int nt = nthreads;
        if ((uint32_t)nt > sh.total_masks) nt = (int)sh.total_masks;
        if (nt < 1) nt = 1;
        pthread_t *th = (pthread_t *)malloc((size_t)nt * sizeof(pthread_t));
        for (int i = 0; i < nt; i++) pthread_create(&th[i], NULL, sweep_worker, &sh);
        for (int i = 0; i < nt; i++) pthread_join(th[i], NULL);
        free(th);
        pthread_mutex_destroy(&sh.lock);

        double dt = now_sec() - t0;
        const char *verdict = (sh.trunc_masks == 0 && sh.cyclic_masks == 0)
                              ? "EXACT_DFA_DAG_REFUTED_ALL_L_ALL_K_WIRES"
                              : (sh.trunc_masks == 0 ? "EXACT_DFA_CLASSIFIED_WITH_CYCLES" : "HAS_TRUNCATED");
        printf("DFA_SWEEP base=%d p=%d masks=%u dag=%u cyclic=%u(comp1=%u,sym1=%u,k>=2=%u) trunc=%u tot_states=%llu max_st=%d max_d=%d time=%.4fs verdict=%s\n",
               b, p, sh.total_masks, sh.dag_refuted, sh.cyclic_masks,
               sh.comp_self_masks, sh.sym_self_masks, sh.multi_wire_only_masks,
               sh.trunc_masks, (unsigned long long)sh.total_states,
               sh.max_states_seen, sh.max_depth_seen, dt, verdict);
        fflush(stdout);
    }
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage:\n"
                        "  %s inspect <base> <p> <hex_ovf_mask> <max_states>\n"
                        "  %s sweep <base> <p_min> <p_max> <max_states_per_mask> [threads]\n",
                argv[0], argv[0]);
        return 1;
    }
    if (strcmp(argv[1], "inspect") == 0 && argc >= 6) {
        int b = atoi(argv[2]);
        int p = atoi(argv[3]);
        uint32_t ovf = (uint32_t)strtoul(argv[4], NULL, 16);
        int32_t max_st = atoi(argv[5]);
        run_inspect(b, p, ovf, max_st);
    } else if (strcmp(argv[1], "sweep") == 0 && argc >= 6) {
        int b = atoi(argv[2]);
        int p_min = atoi(argv[3]);
        int p_max = atoi(argv[4]);
        int32_t max_st = atoi(argv[5]);
        int nt = (argc >= 7) ? atoi(argv[6]) : 12;
        run_sweep(b, p_min, p_max, max_st, nt);
    } else {
        fprintf(stderr, "Invalid args.\n");
        return 1;
    }
    return 0;
}
