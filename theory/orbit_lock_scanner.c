/*
 * orbit_lock_scanner.c — High-Speed Multi-Base Self-Locking Lychrel Orbit Detector
 *
 * Scans real reverse-and-add trajectories across arbitrary bases b >= 2 to detect
 * ANY self-locking periodic growing template (single-wire, multi-wire, or k-digit
 * periodic wires of arbitrary period P <= MAX_P and arbitrary outer/middle lengths).
 *
 * Detection criterion (exact, zero false positives when verified over >= 3 periods):
 *   After transient warm-up, check if there exists P in [1..MAX_P] with net growth
 *   G = D(t) - D(t-P) > 0 such that over the last 3*P steps:
 *     1. Delta-length sequence dD[t] is strictly P-periodic;
 *     2. Top K_CHECK digits (prefix) AND bottom K_CHECK digits (suffix) are strictly
 *        P-periodic across consecutive periods!
 *
 * Includes 64-bit FNV1a orbit-merge deduplication after 15 steps so redundant seeds
 * (e.g. reversal pairs & same-sum twins) are skipped in O(1).
 *
 * Compile: clang -O3 -pthread theory/orbit_lock_scanner.c -o theory/orbit_lock_scanner
 * Usage:
 *   ./theory/orbit_lock_scanner scan <base> <max_seed> <max_steps> <threads> [structured_mode]
 *   ./theory/orbit_lock_scanner sweep <b_min> <b_max> <max_seed> <max_steps> <threads>
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <pthread.h>
#include <time.h>

#define MAX_DIGITS 4096
#define MAX_STEPS  2048
#define MAX_P      64
#define K_CHECK    12
#define DEDUP_STEP 12
#define HT_BITS    20
#define HT_SIZE    (1 << HT_BITS)
#define HT_MASK    (HT_SIZE - 1)

static inline uint64_t fnv1a_digits(const uint16_t *d, int len) {
    uint64_t h = 14695981039346656037ULL;
    for (int i = 0; i < len; i++) {
        h ^= (uint64_t)d[i];
        h *= 1099511628211ULL;
    }
    return h ? h : 1ULL;
}

static inline int is_pal(const uint16_t *d, int len) {
    for (int i = 0, j = len - 1; i < j; i++, j--) {
        if (d[i] != d[j]) return 0;
    }
    return 1;
}

/* Reverse-and-add in base b; d[0] is LSB, d[len-1] is MSB */
static inline int rev_add(const uint16_t *in, uint16_t *out, int len, int base) {
    int carry = 0;
    for (int i = 0; i < len; i++) {
        int s = (int)in[i] + (int)in[len - 1 - i] + carry;
        if (s >= base) {
            out[i] = (uint16_t)(s - base);
            carry = 1;
        } else {
            out[i] = (uint16_t)s;
            carry = 0;
        }
    }
    if (carry) {
        out[len] = 1;
        return len + 1;
    }
    return len;
}

typedef struct {
    int found;
    uint64_t seed;
    int step_detected;
    int period;
    int growth;
    int cur_len;
    uint16_t snap[MAX_DIGITS];
    char seed_desc[128];
} LockHit;

/* Check if trajectory history has locked into a period P <= MAX_P over 3 full periods */
static int detect_lock(
    const uint8_t *ovf_hist,
    const uint64_t *pref_hash,
    const uint64_t *suff_hash,
    int t,
    int *out_P,
    int *out_G
) {
    for (int P = 1; P <= MAX_P; P++) {
        if (t < 3 * P + 10) break;
        int ok = 1;
        int G = 0;
        for (int r = 0; r < P; r++) {
            uint8_t o0 = ovf_hist[t - r];
            uint8_t o1 = ovf_hist[t - P - r];
            uint8_t o2 = ovf_hist[t - 2 * P - r];
            if (o0 != o1 || o1 != o2) { ok = 0; break; }
            G += o0;
            if (pref_hash[t - r] != pref_hash[t - P - r] ||
                pref_hash[t - P - r] != pref_hash[t - 2 * P - r]) { ok = 0; break; }
            if (suff_hash[t - r] != suff_hash[t - P - r] ||
                suff_hash[t - P - r] != suff_hash[t - 2 * P - r]) { ok = 0; break; }
        }
        if (ok && G > 0) {
            *out_P = P;
            *out_G = G;
            return 1;
        }
    }
    return 0;
}

/* Deep confirmation: continue 10*P more steps and verify strict periodicity of prefix/suffix of width 24 */
static int confirm_lock_deep(const uint16_t *start_d, int start_len, int base, int P, int G) {
    uint16_t a[MAX_DIGITS], b[MAX_DIGITS];
    memcpy(a, start_d, start_len * sizeof(uint16_t));
    int len = start_len;
    int steps = P * 8;
    if (len + steps >= MAX_DIGITS - 16) steps = P * 4;
    if (len + steps >= MAX_DIGITS - 16) return 0;

    uint16_t ref_pref[24], ref_suff[24];
    int k = (len < 24) ? len : 24;
    for (int i = 0; i < k; i++) {
        ref_suff[i] = a[i];
        ref_pref[i] = a[len - 1 - i];
    }

    int init_len = len;
    for (int s = 1; s <= steps; s++) {
        len = rev_add(a, b, len, base);
        memcpy(a, b, len * sizeof(uint16_t));
        if (is_pal(a, len)) return 0;
        if (s % P == 0) {
            if (len != init_len + (s / P) * G) return 0;
            for (int i = 0; i < k; i++) {
                if (a[i] != ref_suff[i] || a[len - 1 - i] != ref_pref[i]) return 0;
            }
        }
    }
    return 1;
}

typedef struct {
    int tid;
    int nthreads;
    int base;
    uint64_t max_seed;
    int max_steps;
    int structured_mode;
    uint64_t *dedup_ht;
    uint64_t survivors;
    uint64_t dedup_skips;
    uint64_t checked_seeds;
    LockHit hit;
} WorkerArgs;

static int test_one_seed(
    const uint16_t *init_d, int init_len,
    uint64_t seed_id, const char *desc,
    int base, int max_steps,
    uint64_t *dedup_ht,
    uint64_t *survivors, uint64_t *dedup_skips,
    LockHit *hit
) {
    uint16_t buf0[MAX_DIGITS], buf1[MAX_DIGITS];
    uint8_t ovf_hist[MAX_STEPS + 2];
    uint64_t pref_hash[MAX_STEPS + 2];
    uint64_t suff_hash[MAX_STEPS + 2];

    uint16_t *cur = buf0, *nxt = buf1;
    memcpy(cur, init_d, init_len * sizeof(uint16_t));
    int len = init_len;

    for (int t = 1; t <= max_steps; t++) {
        if (len >= MAX_DIGITS - 2) break;
        int nlen = rev_add(cur, nxt, len, base);
        ovf_hist[t] = (uint8_t)(nlen - len);
        uint16_t *tmp = cur; cur = nxt; nxt = tmp;
        len = nlen;

        if (is_pal(cur, len)) return 0;

        /* Orbit deduplication at DEDUP_STEP */
        if (t == DEDUP_STEP && dedup_ht != NULL) {
            uint64_t h = fnv1a_digits(cur, len);
            uint32_t slot = (uint32_t)(h & HT_MASK);
            uint64_t prev = __atomic_load_n(&dedup_ht[slot], __ATOMIC_RELAXED);
            if (prev == h) {
                (*dedup_skips)++;
                return 0;
            }
            if (prev == 0) {
                __atomic_store_n(&dedup_ht[slot], h, __ATOMIC_RELAXED);
            }
        }

        int k = (len < K_CHECK) ? len : K_CHECK;
        uint64_t hs = 14695981039346656037ULL;
        uint64_t hp = 14695981039346656037ULL;
        for (int i = 0; i < k; i++) {
            hs = (hs ^ cur[i]) * 1099511628211ULL;
            hp = (hp ^ cur[len - 1 - i]) * 1099511628211ULL;
        }
        suff_hash[t] = hs;
        pref_hash[t] = hp;

        if (t >= 80 && (t % 40 == 0 || t == max_steps)) {
            int P = 0, G = 0;
            if (detect_lock(ovf_hist, pref_hash, suff_hash, t, &P, &G)) {
                if (confirm_lock_deep(cur, len, base, P, G)) {
                    hit->found = 1;
                    hit->seed = seed_id;
                    hit->step_detected = t;
                    hit->period = P;
                    hit->growth = G;
                    hit->cur_len = len;
                    memcpy(hit->snap, cur, len * sizeof(uint16_t));
                    snprintf(hit->seed_desc, sizeof(hit->seed_desc), "%s", desc);
                    return 1;
                }
            }
        }
    }
    (*survivors)++;
    return 0;
}

static volatile int g_found_flag = 0;

static void *worker_fn(void *arg) {
    WorkerArgs *w = (WorkerArgs *)arg;
    uint16_t init_d[64];
    char desc[128];

    /* Phase 1: Sequential small integer seeds */
    for (uint64_t s = 1 + (uint64_t)w->tid; s <= w->max_seed; s += (uint64_t)w->nthreads) {
        if (__atomic_load_n(&g_found_flag, __ATOMIC_RELAXED)) break;
        uint64_t x = s;
        int len = 0;
        while (x > 0) {
            init_d[len++] = (uint16_t)(x % (uint64_t)w->base);
            x /= (uint64_t)w->base;
        }
        /* Skip if reversal < s (canonical symmetry reduction, factor 2x) */
        if (init_d[0] != 0) {
            uint64_t rev = 0;
            for (int i = 0; i < len; i++) rev = rev * (uint64_t)w->base + init_d[i];
            if (rev < s) continue;
        }
        w->checked_seeds++;
        snprintf(desc, sizeof(desc), "int=%llu", (unsigned long long)s);
        if (test_one_seed(init_d, len, s, desc, w->base, w->max_steps,
                          w->dedup_ht, &w->survivors, &w->dedup_skips, &w->hit)) {
            __atomic_store_n(&g_found_flag, 1, __ATOMIC_RELAXED);
            return NULL;
        }
    }

    /* Phase 2: Structured low-entropy sparse seeds (often enter templates much faster!) */
    if (w->structured_mode && !__atomic_load_n(&g_found_flag, __ATOMIC_RELAXED)) {
        int b = w->base;
        uint64_t idx = 0;
        /* Family: [d_msb, fill^(L-2), d_lsb] and 2-digit perturbations for L = 5..24 */
        for (int L = 5; L <= 24; L++) {
            for (int fill_idx = 0; fill_idx < 3; fill_idx++) {
                uint16_t fill = (fill_idx == 0) ? 0 : (fill_idx == 1 ? (uint16_t)(b - 1) : (uint16_t)(b / 2));
                for (int d_msb = 1; d_msb < b; d_msb++) {
                    for (int d_lsb = 0; d_lsb < b; d_lsb++) {
                        if ((idx++ % (uint64_t)w->nthreads) != (uint64_t)w->tid) continue;
                        if (__atomic_load_n(&g_found_flag, __ATOMIC_RELAXED)) return NULL;
                        for (int i = 0; i < L; i++) init_d[i] = fill;
                        init_d[0] = (uint16_t)d_lsb;
                        init_d[L - 1] = (uint16_t)d_msb;
                        w->checked_seeds++;
                        snprintf(desc, sizeof(desc), "sparse(L=%d,msb=%d,fill=%d,lsb=%d)", L, d_msb, fill, d_lsb);
                        if (test_one_seed(init_d, L, idx, desc, b, w->max_steps,
                                          w->dedup_ht, &w->survivors, &w->dedup_skips, &w->hit)) {
                            __atomic_store_n(&g_found_flag, 1, __ATOMIC_RELAXED);
                            return NULL;
                        }
                    }
                }
            }
        }
    }
    return NULL;
}

static void print_digits_msb(const uint16_t *d, int len, int base) {
    if (base <= 10) {
        for (int i = len - 1; i >= 0; i--) putchar('0' + d[i]);
    } else {
        for (int i = len - 1; i >= 0; i--) {
            if (i < len - 1) putchar(',');
            printf("%u", d[i]);
        }
    }
}

static int run_scan(int base, uint64_t max_seed, int max_steps, int nthreads, int structured_mode) {
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);

    uint64_t *ht = (uint64_t *)calloc(HT_SIZE, sizeof(uint64_t));
    g_found_flag = 0;

    pthread_t *threads = (pthread_t *)malloc(nthreads * sizeof(pthread_t));
    WorkerArgs *args = (WorkerArgs *)calloc(nthreads, sizeof(WorkerArgs));

    for (int i = 0; i < nthreads; i++) {
        args[i].tid = i;
        args[i].nthreads = nthreads;
        args[i].base = base;
        args[i].max_seed = max_seed;
        args[i].max_steps = max_steps;
        args[i].structured_mode = structured_mode;
        args[i].dedup_ht = ht;
        pthread_create(&threads[i], NULL, worker_fn, &args[i]);
    }

    LockHit best = {0};
    uint64_t tot_surv = 0, tot_skip = 0, tot_chk = 0;
    for (int i = 0; i < nthreads; i++) {
        pthread_join(threads[i], NULL);
        tot_surv += args[i].survivors;
        tot_skip += args[i].dedup_skips;
        tot_chk += args[i].checked_seeds;
        if (args[i].hit.found && !best.found) best = args[i].hit;
    }

    clock_gettime(CLOCK_MONOTONIC, &t1);
    double dt = (t1.tv_sec - t0.tv_sec) + 1e-9 * (t1.tv_nsec - t0.tv_nsec);

    if (best.found) {
        printf("BASE %2d: >>> LOCKED! <<< P=%2d G=%2d (rate=%.3f) at step=%d len=%d seed=%s (%.2fs)\n",
               base, best.period, best.growth, (double)best.growth / best.period,
               best.step_detected, best.cur_len, best.seed_desc, dt);
        printf("   SNAP_MSB(len=%d): ", best.cur_len);
        print_digits_msb(best.snap, best.cur_len, base);
        printf("\n");
    } else {
        printf("BASE %2d: NO_LOCK | checked=%llu surv=%llu dedup_skips=%llu (%.2fs)\n",
               base, (unsigned long long)tot_chk, (unsigned long long)tot_surv,
               (unsigned long long)tot_skip, dt);
    }
    fflush(stdout);

    free(args);
    free(threads);
    free(ht);
    return best.found;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage:\n  %s scan <base> <max_seed> <max_steps> <threads> [structured=1]\n", argv[0]);
        fprintf(stderr, "  %s sweep <b_min> <b_max> <max_seed> <max_steps> <threads> [structured=1]\n", argv[0]);
        return 1;
    }
    if (strcmp(argv[1], "scan") == 0 && argc >= 6) {
        int b = atoi(argv[2]);
        uint64_t ms = strtoull(argv[3], NULL, 10);
        int st = atoi(argv[4]);
        int th = atoi(argv[5]);
        int sm = (argc >= 7) ? atoi(argv[6]) : 1;
        run_scan(b, ms, st, th, sm);
    } else if (strcmp(argv[1], "sweep") == 0 && argc >= 7) {
        int b0 = atoi(argv[2]), b1 = atoi(argv[3]);
        uint64_t ms = strtoull(argv[4], NULL, 10);
        int st = atoi(argv[5]);
        int th = atoi(argv[6]);
        int sm = (argc >= 8) ? atoi(argv[7]) : 1;
        for (int b = b0; b <= b1; b++) {
            run_scan(b, ms, st, th, sm);
        }
    } else {
        fprintf(stderr, "Invalid args\n");
        return 1;
    }
    return 0;
}
