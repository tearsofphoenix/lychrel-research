/*
 * Exhaustive C Search for Clean Fixed-Width-L Decoupled Outer-Block Carry-Conduit Cycles
 * in Base b (specifically checking Base 10 for L = 1, 2, 3, 4 and periods p <= 6).
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>

static inline uint32_t rev_fixed(uint32_t v, int L, uint32_t b) {
    uint32_t r = 0;
    for (int i = 0; i < L; i++) {
        r = r * b + (v % b);
        v /= b;
    }
    return r;
}

typedef struct {
    uint32_t P, S, wL;
    int dep, ovf, nonpal;
} Frame;

static uint64_t search_L(uint32_t b, int L, int max_p, uint32_t *sample_P, uint32_t *sample_S, int *sample_p) {
    uint32_t B = 1;
    for (int i = 0; i < L; i++) B *= b;
    uint32_t minP = B / b;

    /* Precompute rev table */
    uint32_t *REV = (uint32_t *)malloc(B * sizeof(uint32_t));
    for (uint32_t v = 0; v < B; v++) REV[v] = rev_fixed(v, L, b);

    uint64_t hits = 0;
    Frame stack[64];

    for (uint32_t wL0 = 0; wL0 <= b - 1; wL0 += (b - 1)) {
        for (uint32_t P0 = minP; P0 < B; P0++) {
            uint32_t rP0 = REV[P0];
            for (uint32_t S0 = 0; S0 < B; S0++) {
                /* Quick step-0 filter: need complementary wire c_right != c_mid for at least one c_mid in {0,1} */
                int sp = 0;
                stack[sp++] = (Frame){P0, S0, wL0, 0, 0, 0};

                while (sp > 0) {
                    Frame f = stack[--sp];
                    if (f.dep > 0 && f.P == P0 && f.S == S0 && f.wL == wL0 && f.ovf > 0 && f.nonpal) {
                        if (hits == 0) {
                            *sample_P = P0;
                            *sample_S = S0;
                            *sample_p = f.dep;
                        }
                        hits++;
                        continue;
                    }
                    if (f.dep >= max_p) continue;

                    uint32_t rP = (f.dep == 0) ? rP0 : REV[f.P];
                    uint32_t rS = REV[f.S];
                    uint32_t s_sum = f.S + rP;
                    uint32_t c_right = (s_sum >= B) ? 1U : 0U;
                    uint32_t Sn = s_sum - (c_right ? B : 0U);
                    uint32_t wRn = c_right ? 0U : (b - 1U);

                    /* Complementary wire requires wLn + wRn == b - 1 <=> c_mid == 1 - c_right! */
                    uint32_t c_mid = 1U - c_right;
                    uint32_t wLn = c_mid ? 0U : (b - 1U);

                    uint32_t p_sum = f.P + rS + c_mid;
                    int ov = 0;
                    uint32_t Pn;
                    if (p_sum >= B) {
                        if ((p_sum % b) != wLn) continue; /* clean absorption fails */
                        Pn = p_sum / b;
                        ov = 1;
                    } else {
                        Pn = p_sum;
                    }
                    int np = f.nonpal || (f.P != rS);
                    stack[sp++] = (Frame){Pn, Sn, wLn, f.dep + 1, f.ovf + ov, np};
                }
            }
        }
    }
    free(REV);
    return hits;
}

int main(void) {
    struct { uint32_t b; int L; int max_p; } tests[] = {
        {2, 2, 6}, {4, 2, 6}, {8, 2, 6}, {16, 2, 6},
        {6, 2, 6}, {6, 3, 6}, {6, 4, 6},
        {10, 1, 8}, {10, 2, 8}, {10, 3, 8}, {10, 4, 6},
        {11, 2, 6}, {11, 3, 6},
    };
    int n = (int)(sizeof(tests) / sizeof(tests[0]));
    for (int i = 0; i < n; i++) {
        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        uint32_t sP = 0, sS = 0;
        int sp = 0;
        uint64_t hits = search_L(tests[i].b, tests[i].L, tests[i].max_p, &sP, &sS, &sp);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        double dt = (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) * 1e-9;
        printf("base=%2u L=%d max_p=%d -> hits=%6llu (%.3fs)",
               tests[i].b, tests[i].L, tests[i].max_p, (unsigned long long)hits, dt);
        if (hits > 0) printf("  sample: P0=%u, S0=%u, p=%d", sP, sS, sp);
        printf("\n");
        fflush(stdout);
    }
    return 0;
}
