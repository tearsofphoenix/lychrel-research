/*
 * High-Performance Big-Integer Lychrel (Reverse-and-Add) Engine
 * Base-10^9 limb representation with O(1) palindrome early-exit,
 * exact limb-aligned reversal, telemetry snapshots, and multi-threaded range scan.
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include <pthread.h>

#define BASE 1000000000U
#define DIGITS_PER_LIMB 9

static uint32_t REV3[1000];
static uint32_t POW10[10] = {
    1U, 10U, 100U, 1000U, 10000U, 100000U,
    1000000U, 10000000U, 100000000U, 1000000000U
};

static void init_tables(void) {
    for (uint32_t i = 0; i < 1000; i++) {
        uint32_t a = i / 100;
        uint32_t b = (i / 10) % 10;
        uint32_t c = i % 10;
        REV3[i] = c * 100 + b * 10 + a;
    }
}

static inline uint32_t rev9(uint32_t x) {
    uint32_t hi = x / 1000000U;
    uint32_t rem = x - hi * 1000000U;
    uint32_t mid = rem / 1000U;
    uint32_t lo = rem - mid * 1000U;
    return REV3[lo] * 1000000U + REV3[mid] * 1000U + REV3[hi];
}

typedef struct {
    uint32_t *limbs;
    uint32_t *tmp;
    size_t cap;
    size_t len;       /* number of active limbs */
    size_t digits;    /* exact decimal digit count */
    int top_r;        /* digits in top limb: 1..9 */
} BigInt;

static void bigint_init(BigInt *b, size_t init_cap) {
    b->cap = init_cap > 16 ? init_cap : 16;
    b->limbs = (uint32_t *)calloc(b->cap, sizeof(uint32_t));
    b->tmp = (uint32_t *)calloc(b->cap, sizeof(uint32_t));
    b->len = 0;
    b->digits = 0;
    b->top_r = 0;
}

static void bigint_free(BigInt *b) {
    free(b->limbs);
    free(b->tmp);
    b->limbs = b->tmp = NULL;
}

static void bigint_ensure(BigInt *b, size_t need) {
    if (need <= b->cap) return;
    size_t new_cap = b->cap * 2;
    while (new_cap < need) new_cap *= 2;
    b->limbs = (uint32_t *)realloc(b->limbs, new_cap * sizeof(uint32_t));
    b->tmp = (uint32_t *)realloc(b->tmp, new_cap * sizeof(uint32_t));
    b->cap = new_cap;
}

static void bigint_from_str(BigInt *b, const char *s) {
    while (*s == '0' && s[1] != '\0') s++;
    size_t n = strlen(s);
    size_t num_limbs = (n + DIGITS_PER_LIMB - 1) / DIGITS_PER_LIMB;
    bigint_ensure(b, num_limbs + 4);
    b->len = num_limbs;
    b->digits = n;
    b->top_r = (int)(n % DIGITS_PER_LIMB);
    if (b->top_r == 0) b->top_r = DIGITS_PER_LIMB;

    size_t pos = n;
    for (size_t j = 0; j < num_limbs; j++) {
        size_t start = pos >= DIGITS_PER_LIMB ? pos - DIGITS_PER_LIMB : 0;
        uint32_t val = 0;
        for (size_t p = start; p < pos; p++) {
            val = val * 10U + (uint32_t)(s[p] - '0');
        }
        b->limbs[j] = val;
        pos = start;
    }
}

static void bigint_to_str(const BigInt *b, char *out) {
    char *p = out;
    p += sprintf(p, "%u", b->limbs[b->len - 1]);
    for (size_t j = b->len - 1; j > 0; j--) {
        p += sprintf(p, "%09u", b->limbs[j - 1]);
    }
    *p = '\0';
}

static uint64_t bigint_fnv1a(const BigInt *b) {
    uint64_t h = 14695981039346656037ULL;
    for (size_t j = 0; j < b->len; j++) {
        uint32_t v = b->limbs[j];
        for (int k = 0; k < 4; k++) {
            h ^= (v >> (8 * k)) & 0xFF;
            h *= 1099511628211ULL;
        }
    }
    return h;
}

/* Fast O(1) expected-time palindrome check */
static inline int bigint_is_palindrome(const BigInt *b) {
    const size_t L = b->len;
    const int r = b->top_r;
    const uint32_t *a = b->limbs;

    if (r == DIGITS_PER_LIMB) {
        size_t half = (L + 1) / 2;
        for (size_t j = 0; j < half; j++) {
            if (a[j] != rev9(a[L - 1 - j])) return 0;
        }
        return 1;
    } else {
        const uint32_t top_pow = POW10[r];
        const uint32_t comp_pow = POW10[DIGITS_PER_LIMB - r];
        size_t half = (L + 1) / 2;
        uint32_t r_cur = rev9(a[L - 1]);
        for (size_t j = 0; j < half; j++) {
            size_t q = L - 1 - j;
            uint32_t r_prev = (q > 0) ? rev9(a[q - 1]) : 0;
            uint32_t rev_limb = (r_cur / comp_pow) + (r_prev % comp_pow) * top_pow;
            if (a[j] != rev_limb) return 0;
            r_cur = r_prev;
        }
        return 1;
    }
}

/* Perform one reverse-and-add step: b = b + rev(b). Returns 1 if digit length increased, else 0. */
static inline int bigint_rev_add_step(BigInt *b) {
    bigint_ensure(b, b->len + 2);
    const size_t L = b->len;
    const int r = b->top_r;
    const uint32_t *a = b->limbs;
    uint32_t *dst = b->tmp;
    uint32_t carry = 0;

    if (r == DIGITS_PER_LIMB) {
        for (size_t j = 0; j < L; j++) {
            uint32_t rv = rev9(a[L - 1 - j]);
            uint32_t sum = a[j] + rv + carry;
            if (sum >= BASE) {
                sum -= BASE;
                carry = 1;
            } else {
                carry = 0;
            }
            dst[j] = sum;
        }
        if (carry) {
            dst[L] = 1;
            b->len = L + 1;
            b->digits += 1;
            b->top_r = 1;
        }
        uint32_t *swap = b->limbs;
        b->limbs = b->tmp;
        b->tmp = swap;
        return (int)carry;
    } else {
        const uint32_t top_pow = POW10[r];
        const uint32_t comp_pow = POW10[DIGITS_PER_LIMB - r];
        uint32_t r_cur = rev9(a[L - 1]);
        for (size_t j = 0; j < L - 1; j++) {
            size_t q = L - 1 - j;
            uint32_t r_prev = rev9(a[q - 1]);
            uint32_t rv = (r_cur / comp_pow) + (r_prev % comp_pow) * top_pow;
            uint32_t sum = a[j] + rv + carry;
            if (sum >= BASE) {
                sum -= BASE;
                carry = 1;
            } else {
                carry = 0;
            }
            dst[j] = sum;
            r_cur = r_prev;
        }
        /* Final limb j = L - 1, q = 0 */
        uint32_t rv_last = r_cur / comp_pow;
        uint32_t sum_last = a[L - 1] + rv_last + carry;
        dst[L - 1] = sum_last;

        int expanded = 0;
        if (sum_last >= top_pow) {
            expanded = 1;
            b->digits += 1;
            b->top_r = r + 1;
            /* Note: since r <= 8, sum_last < 2 * 10^r <= 2*10^8 < 10^9, never overflows BASE! */
        }
        uint32_t *swap = b->limbs;
        b->limbs = b->tmp;
        b->tmp = swap;
        return expanded;
    }
}

/* Extract decimal digits (least-significant first: digits[0] = units digit) */
static void bigint_extract_digits(const BigInt *b, uint8_t *d) {
    size_t idx = 0;
    for (size_t j = 0; j < b->len - 1; j++) {
        uint32_t v = b->limbs[j];
        for (int k = 0; k < 9; k++) {
            d[idx++] = (uint8_t)(v % 10U);
            v /= 10U;
        }
    }
    uint32_t v = b->limbs[b->len - 1];
    for (int k = 0; k < b->top_r; k++) {
        d[idx++] = (uint8_t)(v % 10U);
        v /= 10U;
    }
}

/* Emit detailed statistical snapshot JSON line for current state */
static void emit_snapshot(FILE *fp, uint64_t step, const BigInt *b, int last_expanded) {
    size_t D = b->digits;
    uint8_t *d = (uint8_t *)malloc(D);
    bigint_extract_digits(b, d);

    uint64_t counts_all[10] = {0};
    uint64_t counts_bulk[10] = {0};
    uint64_t pair_sum_hist[19] = {0};
    uint64_t diff_hist[10] = {0}; /* (d[i] - d[D-1-i] + 10) % 10 */
    uint64_t mirror_matches = 0;
    uint64_t carries = 0;
    uint64_t max_carry_run = 0;
    uint64_t cur_carry_run = 0;
    uint64_t carry_run_hist[16] = {0}; /* 0..14, 15+ */

    size_t margin = D > 200 ? 64 : (D / 4);
    for (size_t i = 0; i < D; i++) {
        counts_all[d[i]]++;
        if (i >= margin && i < D - margin) {
            counts_bulk[d[i]]++;
        }
    }

    size_t half = D / 2;
    for (size_t i = 0; i < half; i++) {
        uint8_t lo = d[i];
        uint8_t hi = d[D - 1 - i];
        pair_sum_hist[lo + hi]++;
        uint8_t df = (uint8_t)((lo + 10 - hi) % 10);
        diff_hist[df]++;
        if (lo == hi) mirror_matches++;
    }

    /* Simulate decimal carries for next step to measure carry dynamics */
    int c = 0;
    for (size_t i = 0; i < D; i++) {
        int s = d[i] + d[D - 1 - i] + c;
        if (s >= 10) {
            c = 1;
            carries++;
            cur_carry_run++;
            if (cur_carry_run > max_carry_run) max_carry_run = cur_carry_run;
        } else {
            if (cur_carry_run > 0) {
                carry_run_hist[cur_carry_run < 15 ? cur_carry_run : 15]++;
                cur_carry_run = 0;
            }
            c = 0;
        }
    }
    if (cur_carry_run > 0) {
        carry_run_hist[cur_carry_run < 15 ? cur_carry_run : 15]++;
    }

    /* Prefix (MSB first) and suffix (LSB first) boundary digits up to 32 */
    int k_bnd = D < 32 ? (int)D : 32;

    fprintf(fp, "{\"step\":%llu,\"digits\":%zu,\"last_expanded\":%d,\"hash\":\"%016llx\",",
            (unsigned long long)step, D, last_expanded, (unsigned long long)bigint_fnv1a(b));

    fprintf(fp, "\"counts_all\":[");
    for (int i = 0; i < 10; i++) fprintf(fp, "%llu%s", (unsigned long long)counts_all[i], i < 9 ? "," : "");
    fprintf(fp, "],\"counts_bulk\":[");
    for (int i = 0; i < 10; i++) fprintf(fp, "%llu%s", (unsigned long long)counts_bulk[i], i < 9 ? "," : "");
    fprintf(fp, "],\"pair_sum_hist\":[");
    for (int i = 0; i < 19; i++) fprintf(fp, "%llu%s", (unsigned long long)pair_sum_hist[i], i < 18 ? "," : "");
    fprintf(fp, "],\"diff_hist\":[");
    for (int i = 0; i < 10; i++) fprintf(fp, "%llu%s", (unsigned long long)diff_hist[i], i < 9 ? "," : "");
    fprintf(fp, "],\"mirror_match_rate\":%.8f,\"carry_rate\":%.8f,\"max_carry_run\":%llu,\"carry_run_hist\":[",
            half > 0 ? (double)mirror_matches / (double)half : 1.0,
            (double)carries / (double)D,
            (unsigned long long)max_carry_run);
    for (int i = 1; i < 16; i++) fprintf(fp, "%llu%s", (unsigned long long)carry_run_hist[i], i < 15 ? "," : "");

    fprintf(fp, "],\"msb_digits\":[");
    for (int i = 0; i < k_bnd; i++) fprintf(fp, "%u%s", d[D - 1 - i], i < k_bnd - 1 ? "," : "");
    fprintf(fp, "],\"lsb_digits\":[");
    for (int i = 0; i < k_bnd; i++) fprintf(fp, "%u%s", d[i], i < k_bnd - 1 ? "," : "");
    fprintf(fp, "]}\n");

    free(d);
}

static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

/* Mode 1: Deep single-seed trajectory with telemetry */
static int run_deep(const char *seed_str, uint64_t max_steps, const char *snap_path,
                    const char *boundary_path, int stop_on_pal) {
    BigInt b;
    bigint_init(&b, 65536);
    bigint_from_str(&b, seed_str);

    FILE *sfp = snap_path ? fopen(snap_path, "w") : NULL;
    FILE *bfp = boundary_path ? fopen(boundary_path, "w") : NULL;

    /* Boundary accumulator over all steps: digit counts at offset r=0..31 from MSB and LSB */
    uint64_t msb_hist[32][10] = {{0}};
    uint64_t lsb_hist[32][10] = {{0}};
    uint64_t expanded_count = 0;
    uint64_t prev_expanded_run = 0, expand_trans[2][2] = {{0}};
    int prev_exp = 0;

    double t0 = now_sec();
    uint64_t total_limb_ops = 0;
    int last_exp = 0;
    int found_pal = 0;

    if (sfp) emit_snapshot(sfp, 0, &b, 0);

    for (uint64_t step = 1; step <= max_steps; step++) {
        total_limb_ops += b.len;
        int exp = bigint_rev_add_step(&b);
        if (exp) expanded_count++;
        if (step > 1) expand_trans[prev_exp][exp]++;
        prev_exp = exp;
        last_exp = exp;

        if (stop_on_pal && bigint_is_palindrome(&b)) {
            found_pal = 1;
            double dt = now_sec() - t0;
            printf("PALINDROME seed=%s step=%llu digits=%zu time=%.6fs\n",
                   seed_str, (unsigned long long)step, b.digits, dt);
            if (b.digits <= 200) {
                char buf[256];
                bigint_to_str(&b, buf);
                printf("VALUE=%s\n", buf);
            }
            if (sfp) emit_snapshot(sfp, step, &b, exp);
            break;
        }

        /* Collect boundary histograms for steps >= 1000 (steady-state boundary layer) */
        if (bfp && step >= 1000 && b.digits >= 64) {
            /* Extract bottom 32 digits directly from limbs[0..3] */
            uint32_t v0 = b.limbs[0], v1 = b.limbs[1], v2 = b.limbs[2], v3 = b.limbs[3];
            uint32_t vs[4] = {v0, v1, v2, v3};
            int idx = 0;
            for (int li = 0; li < 4 && idx < 32; li++) {
                uint32_t v = vs[li];
                for (int k = 0; k < 9 && idx < 32; k++) {
                    lsb_hist[idx++][v % 10U]++;
                    v /= 10U;
                }
            }
            /* Extract top 32 digits directly from top limbs */
            int m_idx = 0;
            for (int offset = 0; offset < 5 && m_idx < 32; offset++) {
                uint32_t v = b.limbs[b.len - 1 - offset];
                int nd = (offset == 0) ? b.top_r : 9;
                uint32_t p10 = POW10[nd - 1];
                for (int k = 0; k < nd && m_idx < 32; k++) {
                    uint32_t dig = (v / p10) % 10U;
                    msb_hist[m_idx++][dig]++;
                    p10 /= 10U;
                }
            }
        }

        /* Emit snapshots: dense early, then log/periodic */
        int take_snap = 0;
        if (sfp) {
            if (step <= 200) take_snap = 1;
            else if (step <= 2000 && step % 50 == 0) take_snap = 1;
            else if (step <= 20000 && step % 500 == 0) take_snap = 1;
            else if (step <= 200000 && step % 5000 == 0) take_snap = 1;
            else if (step % 25000 == 0 || step == max_steps) take_snap = 1;
        }
        if (take_snap) {
            emit_snapshot(sfp, step, &b, exp);
        }

        if (step % 100000 == 0 || step == max_steps) {
            double dt = now_sec() - t0;
            double glimbs = (double)total_limb_ops / (dt * 1e9);
            double gdigs = glimbs * 9.0;
            printf("[progress] step=%llu digits=%zu ratio=%.6f elapsed=%.3fs throughput=%.2f Gdig/s hash=%016llx\n",
                   (unsigned long long)step, b.digits, (double)b.digits / (double)step,
                   dt, gdigs, (unsigned long long)bigint_fnv1a(&b));
            fflush(stdout);
        }
    }

    if (bfp) {
        fprintf(bfp, "{\"seed\":\"%s\",\"max_steps\":%llu,\"final_digits\":%zu,\"expanded_count\":%llu,",
                seed_str, (unsigned long long)max_steps, b.digits, (unsigned long long)expanded_count);
        fprintf(bfp, "\"expand_trans\":[[%llu,%llu],[%llu,%llu]],",
                (unsigned long long)expand_trans[0][0], (unsigned long long)expand_trans[0][1],
                (unsigned long long)expand_trans[1][0], (unsigned long long)expand_trans[1][1]);
        fprintf(bfp, "\"msb_hist\":[");
        for (int r = 0; r < 32; r++) {
            fprintf(bfp, "[");
            for (int dg = 0; dg < 10; dg++)
                fprintf(bfp, "%llu%s", (unsigned long long)msb_hist[r][dg], dg < 9 ? "," : "");
            fprintf(bfp, "]%s", r < 31 ? "," : "");
        }
        fprintf(bfp, "],\"lsb_hist\":[");
        for (int r = 0; r < 32; r++) {
            fprintf(bfp, "[");
            for (int dg = 0; dg < 10; dg++)
                fprintf(bfp, "%llu%s", (unsigned long long)lsb_hist[r][dg], dg < 9 ? "," : "");
            fprintf(bfp, "]%s", r < 31 ? "," : "");
        }
        fprintf(bfp, "]}\n");
        fclose(bfp);
    }

    if (sfp) fclose(sfp);

    if (!found_pal) {
        double dt = now_sec() - t0;
        printf("DONE seed=%s steps=%llu digits=%zu elapsed=%.4fs total_limb_ops=%llu throughput_Gdig_s=%.3f hash=%016llx\n",
               seed_str, (unsigned long long)max_steps, b.digits, dt,
               (unsigned long long)total_limb_ops,
               (double)total_limb_ops * 9.0 / (dt * 1e9),
               (unsigned long long)bigint_fnv1a(&b));
    }

    bigint_free(&b);
    return 0;
}

/* Mode 2: Multi-threaded range scan to find Lychrel candidates and delayed palindromes */
typedef struct {
    uint64_t start;
    uint64_t end;
    int max_iters;
    uint64_t candidates;
    uint64_t max_delay_steps;
    uint64_t max_delay_seed;
    uint64_t *delay_hist; /* size max_iters + 2 */
} ScanTask;

static void *scan_worker(void *arg) {
    ScanTask *t = (ScanTask *)arg;
    BigInt b;
    bigint_init(&b, 64);
    char buf[32];

    for (uint64_t n = t->start; n < t->end; n++) {
        /* Quick conversion */
        snprintf(buf, sizeof(buf), "%llu", (unsigned long long)n);
        bigint_from_str(&b, buf);

        int conv = 0;
        for (int step = 1; step <= t->max_iters; step++) {
            bigint_rev_add_step(&b);
            if (bigint_is_palindrome(&b)) {
                conv = step;
                break;
            }
        }
        if (conv == 0) {
            t->candidates++;
            t->delay_hist[t->max_iters + 1]++;
        } else {
            t->delay_hist[conv]++;
            if ((uint64_t)conv > t->max_delay_steps) {
                t->max_delay_steps = (uint64_t)conv;
                t->max_delay_seed = n;
            }
        }
    }
    bigint_free(&b);
    return NULL;
}

static int run_scan(uint64_t limit, int max_iters, int nthreads, const char *out_json) {
    double t0 = now_sec();
    pthread_t *threads = (pthread_t *)malloc((size_t)nthreads * sizeof(pthread_t));
    ScanTask *tasks = (ScanTask *)calloc((size_t)nthreads, sizeof(ScanTask));
    uint64_t chunk = limit / (uint64_t)nthreads;

    for (int i = 0; i < nthreads; i++) {
        tasks[i].start = 1 + (uint64_t)i * chunk;
        tasks[i].end = (i == nthreads - 1) ? (limit + 1) : (1 + (uint64_t)(i + 1) * chunk);
        tasks[i].max_iters = max_iters;
        tasks[i].delay_hist = (uint64_t *)calloc((size_t)(max_iters + 2), sizeof(uint64_t));
        pthread_create(&threads[i], NULL, scan_worker, &tasks[i]);
    }

    uint64_t total_cand = 0;
    uint64_t best_steps = 0, best_seed = 0;
    uint64_t *agg_hist = (uint64_t *)calloc((size_t)(max_iters + 2), sizeof(uint64_t));

    for (int i = 0; i < nthreads; i++) {
        pthread_join(threads[i], NULL);
        total_cand += tasks[i].candidates;
        if (tasks[i].max_delay_steps > best_steps ||
            (tasks[i].max_delay_steps == best_steps && tasks[i].max_delay_seed < best_seed)) {
            best_steps = tasks[i].max_delay_steps;
            best_seed = tasks[i].max_delay_seed;
        }
        for (int k = 0; k <= max_iters + 1; k++) {
            agg_hist[k] += tasks[i].delay_hist[k];
        }
        free(tasks[i].delay_hist);
    }
    double dt = now_sec() - t0;
    printf("SCAN 1..%llu max_iters=%d threads=%d elapsed=%.3fs candidates=%llu (%.4f%%) max_delay=%llu (seed=%llu)\n",
           (unsigned long long)limit, max_iters, nthreads, dt,
           (unsigned long long)total_cand, 100.0 * (double)total_cand / (double)limit,
           (unsigned long long)best_steps, (unsigned long long)best_seed);

    if (out_json) {
        FILE *fp = fopen(out_json, "w");
        if (fp) {
            fprintf(fp, "{\"limit\":%llu,\"max_iters\":%d,\"elapsed_sec\":%.4f,\"candidates\":%llu,\"max_delay_steps\":%llu,\"max_delay_seed\":%llu,\"delay_hist\":[",
                    (unsigned long long)limit, max_iters, dt,
                    (unsigned long long)total_cand,
                    (unsigned long long)best_steps, (unsigned long long)best_seed);
            for (int k = 0; k <= max_iters + 1; k++) {
                fprintf(fp, "%llu%s", (unsigned long long)agg_hist[k], k <= max_iters ? "," : "");
            }
            fprintf(fp, "]}\n");
            fclose(fp);
        }
    }

    free(agg_hist);
    free(tasks);
    free(threads);
    return 0;
}

int main(int argc, char **argv) {
    init_tables();
    if (argc < 2) {
        fprintf(stderr, "Usage:\n");
        fprintf(stderr, "  %s deep <seed> <max_steps> [snap.jsonl] [boundary.json] [stop_on_pal=1]\n", argv[0]);
        fprintf(stderr, "  %s scan <limit> <max_iters> <nthreads> [out.json]\n", argv[0]);
        return 1;
    }
    if (strcmp(argv[1], "deep") == 0) {
        if (argc < 4) return 1;
        const char *seed = argv[2];
        uint64_t max_steps = strtoull(argv[3], NULL, 10);
        const char *snap = argc >= 5 && strcmp(argv[4], "-") != 0 ? argv[4] : NULL;
        const char *bnd = argc >= 6 && strcmp(argv[5], "-") != 0 ? argv[5] : NULL;
        int stop_pal = argc >= 7 ? atoi(argv[6]) : 1;
        return run_deep(seed, max_steps, snap, bnd, stop_pal);
    } else if (strcmp(argv[1], "scan") == 0) {
        if (argc < 5) return 1;
        uint64_t limit = strtoull(argv[2], NULL, 10);
        int max_iters = atoi(argv[3]);
        int nthreads = atoi(argv[4]);
        const char *out_json = argc >= 6 ? argv[5] : NULL;
        return run_scan(limit, max_iters, nthreads, out_json);
    }
    return 1;
}
