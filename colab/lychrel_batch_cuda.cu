/*
 * CUDA Massive Parallel Batch Lychrel & Delayed-Palindrome Scanner
 * Tuned for NVIDIA RTX PRO 6000 Blackwell (24,064 CUDA cores, 96 GB GDDR7)
 *
 * Features:
 *   - 36 limbs (324 decimal digits) per thread -> safely supports up to 700+ iterations.
 *   - Block-level shared-memory reduction (256x fewer global atomics).
 *   - Tracks both exact Lychrel candidate count AND highest-delay palindrome seed.
 *
 * Usage:
 *   ./lychrel_batch_cuda <start_n> <count> <max_iters>
 * Build:
 *   nvcc -O3 -arch=native lychrel_batch_cuda.cu -o lychrel_batch_cuda
 */

#include <cuda_runtime.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>

#define BASE 1000000000U
#define MAX_LIMBS 36

__device__ __constant__ uint32_t d_POW10[10] = {
    1U, 10U, 100U, 1000U, 10000U, 100000U,
    1000000U, 10000000U, 100000000U, 1000000000U
};

#define CUDA_CHECK(call) do { \
    cudaError_t err = (call); \
    if (err != cudaSuccess) { \
        fprintf(stderr, "CUDA error %s:%d: %s\n", __FILE__, __LINE__, cudaGetErrorString(err)); \
        exit(1); \
    } \
} while (0)

__device__ __forceinline__ uint32_t d_rev3(uint32_t x) {
    uint32_t a = x / 100U;
    uint32_t rem = x - a * 100U;
    uint32_t b = rem / 10U;
    uint32_t c = rem - b * 10U;
    return c * 100U + b * 10U + a;
}

__device__ __forceinline__ uint32_t d_rev9(uint32_t x) {
    uint32_t hi = x / 1000000U;
    uint32_t rem = x - hi * 1000000U;
    uint32_t mid = rem / 1000U;
    uint32_t lo = rem - mid * 1000U;
    return d_rev3(lo) * 1000000U + d_rev3(mid) * 1000U + d_rev3(hi);
}

__global__ void kernel_batch_scan(
    uint64_t start_n,
    uint64_t count,
    uint32_t max_iters,
    unsigned long long *d_cand_count,
    unsigned long long *d_max_packed /* (steps << 44) | seed_offset */
) {
    __shared__ unsigned int s_cand;
    __shared__ unsigned long long s_max_packed;
    if (threadIdx.x == 0) {
        s_cand = 0;
        s_max_packed = 0;
    }
    __syncthreads();

    uint64_t tid = (uint64_t)blockIdx.x * blockDim.x + threadIdx.x;
    if (tid < count) {
        uint64_t n = start_n + tid;
        if (n > 0ULL) {
            uint32_t a[MAX_LIMBS];
            uint32_t tmp[MAX_LIMBS];

            uint32_t len = 0;
            uint32_t top_r = 0;
            {
                uint64_t v = n;
                while (v > 0ULL) {
                    a[len++] = (uint32_t)(v % BASE);
                    v /= BASE;
                }
                uint32_t tv = a[len - 1];
                while (tv > 0U) { top_r++; tv /= 10U; }
            }

            uint32_t conv_step = 0;
            for (uint32_t step = 1; step <= max_iters; step++) {
                uint32_t carry = 0;
                if (top_r == 9U) {
                    for (uint32_t j = 0; j < len; j++) {
                        uint32_t rv = d_rev9(a[len - 1U - j]);
                        uint32_t sum = a[j] + rv + carry;
                        if (sum >= BASE) { sum -= BASE; carry = 1U; }
                        else { carry = 0U; }
                        tmp[j] = sum;
                    }
                    if (carry) {
                        if (len >= MAX_LIMBS - 1U) { conv_step = 0; break; }
                        tmp[len++] = 1U;
                        top_r = 1U;
                    }
                } else {
                    uint32_t tp = d_POW10[top_r];
                    uint32_t cp = d_POW10[9U - top_r];
                    uint32_t rc = d_rev9(a[len - 1U]);
                    for (uint32_t j = 0; j + 1U < len; j++) {
                        uint32_t rp = d_rev9(a[len - 2U - j]);
                        uint32_t rv = (rc / cp) + (rp % cp) * tp;
                        uint32_t sum = a[j] + rv + carry;
                        if (sum >= BASE) { sum -= BASE; carry = 1U; }
                        else { carry = 0U; }
                        tmp[j] = sum;
                        rc = rp;
                    }
                    uint32_t sum_last = a[len - 1U] + (rc / cp) + carry;
                    tmp[len - 1U] = sum_last;
                    if (sum_last >= tp) top_r++;
                }

                for (uint32_t j = 0; j < len; j++) a[j] = tmp[j];

                bool is_pal = true;
                uint32_t half_len = (len + 1U) / 2U;
                if (top_r == 9U) {
                    for (uint32_t j = 0; j < half_len; j++) {
                        if (a[j] != d_rev9(a[len - 1U - j])) { is_pal = false; break; }
                    }
                } else {
                    uint32_t tp = d_POW10[top_r], cp = d_POW10[9U - top_r];
                    uint32_t rc = d_rev9(a[len - 1U]);
                    for (uint32_t j = 0; j < half_len; j++) {
                        uint32_t q = len - 1U - j;
                        uint32_t rp = (q > 0U) ? d_rev9(a[q - 1U]) : 0U;
                        uint32_t rv = (rc / cp) + (rp % cp) * tp;
                        if (a[j] != rv) { is_pal = false; break; }
                        rc = rp;
                    }
                }
                if (is_pal) { conv_step = step; break; }
            }

            if (conv_step == 0) {
                atomicAdd(&s_cand, 1U);
            } else if (conv_step >= 40) {
                unsigned long long packed = ((unsigned long long)conv_step << 44) |
                                            (unsigned long long)(tid & ((1ULL << 44) - 1ULL));
                atomicMax(&s_max_packed, packed);
            }
        }
    }

    __syncthreads();
    if (threadIdx.x == 0) {
        if (s_cand > 0U) atomicAdd(d_cand_count, (unsigned long long)s_cand);
        if (s_max_packed > 0ULL) atomicMax(d_max_packed, s_max_packed);
    }
}

static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "Usage: %s <start_n> <count> <max_iters>\n", argv[0]);
        return 1;
    }
    uint64_t start_n = strtoull(argv[1], NULL, 10);
    uint64_t total_count = strtoull(argv[2], NULL, 10);
    uint32_t max_iters = (uint32_t)strtoul(argv[3], NULL, 10);

    cudaDeviceProp prop;
    CUDA_CHECK(cudaGetDeviceProperties(&prop, 0));
    printf("CUDA Batch Scanner on %s (SM %d.%d, %d SMs, %.1f GB VRAM)\n",
           prop.name, prop.major, prop.minor, prop.multiProcessorCount,
           (double)prop.totalGlobalMem / (1024.0 * 1024.0 * 1024.0));

    unsigned long long *d_cand, *d_maxp;
    CUDA_CHECK(cudaMalloc(&d_cand, sizeof(unsigned long long)));
    CUDA_CHECK(cudaMalloc(&d_maxp, sizeof(unsigned long long)));

    double t0 = now_sec();
    uint64_t chunk = 50000000ULL;
    uint32_t threads = 256U;

    unsigned long long best_step = 0, best_seed = 0, total_cands = 0;

    for (uint64_t off = 0; off < total_count; off += chunk) {
        uint64_t cur = (total_count - off < chunk) ? (total_count - off) : chunk;
        CUDA_CHECK(cudaMemset(d_cand, 0, sizeof(unsigned long long)));
        CUDA_CHECK(cudaMemset(d_maxp, 0, sizeof(unsigned long long)));

        uint64_t grid = (cur + threads - 1ULL) / threads;
        kernel_batch_scan<<<(uint32_t)grid, threads>>>(start_n + off, cur, max_iters, d_cand, d_maxp);
        CUDA_CHECK(cudaDeviceSynchronize());

        unsigned long long h_c = 0, h_m = 0;
        CUDA_CHECK(cudaMemcpy(&h_c, d_cand, sizeof(unsigned long long), cudaMemcpyDeviceToHost));
        CUDA_CHECK(cudaMemcpy(&h_m, d_maxp, sizeof(unsigned long long), cudaMemcpyDeviceToHost));
        total_cands += h_c;

        unsigned long long st = h_m >> 44;
        unsigned long long sd = start_n + off + (h_m & ((1ULL << 44) - 1ULL));
        if (st > best_step) { best_step = st; best_seed = sd; }

        double dt = now_sec() - t0;
        printf("  scanned %llu / %llu (%.2fs, %.2f Mseeds/s) | cands=%llu (%.3f%%) | best_delay=%llu (seed=%llu)\n",
               (unsigned long long)(off + cur), (unsigned long long)total_count, dt,
               (double)(off + cur) / (dt * 1e6),
               total_cands, 100.0 * (double)total_cands / (double)(off + cur),
               best_step, best_seed);
        fflush(stdout);
    }

    double dt = now_sec() - t0;
    printf("DONE CUDA_BATCH range=[%llu..%llu] max_iters=%u elapsed=%.3fs throughput=%.2f Mseeds/s candidates=%llu (%.4f%%) max_delay=%llu (seed=%llu)\n",
           (unsigned long long)start_n, (unsigned long long)(start_n + total_count - 1),
           max_iters, dt, (double)total_count / (dt * 1e6),
           total_cands, 100.0 * (double)total_cands / (double)total_count,
           best_step, best_seed);

    cudaFree(d_cand);
    cudaFree(d_maxp);
    return 0;
}
