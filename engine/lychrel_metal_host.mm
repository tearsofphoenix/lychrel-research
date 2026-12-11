/*
 * Apple Silicon Metal GPU Host Driver for Lychrel Research
 * Supports:
 *   1) batch <start> <count> <max_iters> [out.json]  -- Massive parallel GPU scan
 *   2) verify196 <steps>                             -- Exact GPU vs CPU hash verification on 196
 *   3) bench_single <digits_M> <iters>               -- Huge-integer parallel GPU throughput benchmark
 */

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

static const uint32_t BASE = 1000000000U;
static const uint32_t POW10[10] = {
    1U, 10U, 100U, 1000U, 10000U, 100000U,
    1000000U, 10000000U, 100000000U, 1000000000U
};

struct StepParams {
    uint32_t len;
    uint32_t top_r;
    uint32_t block_size;
    uint32_t num_blocks;
};

static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static uint64_t fnv1a_limbs(const uint32_t *limbs, size_t len) {
    uint64_t h = 14695981039346656037ULL;
    for (size_t j = 0; j < len; j++) {
        uint32_t v = limbs[j];
        for (int k = 0; k < 4; k++) {
            h ^= (v >> (8 * k)) & 0xFF;
            h *= 1099511628211ULL;
        }
    }
    return h;
}

static id<MTLLibrary> load_metal_library(id<MTLDevice> device, const char *metal_path) {
    NSError *err = nil;
    NSString *src = [NSString stringWithContentsOfFile:[NSString stringWithUTF8String:metal_path]
                                              encoding:NSUTF8StringEncoding
                                                 error:&err];
    if (!src) {
        fprintf(stderr, "Failed to read %s: %s\n", metal_path, [[err localizedDescription] UTF8String]);
        return nil;
    }
    MTLCompileOptions *opts = [[MTLCompileOptions alloc] init];
    id<MTLLibrary> lib = [device newLibraryWithSource:src options:opts error:&err];
    if (!lib) {
        fprintf(stderr, "Metal compile error: %s\n", [[err localizedDescription] UTF8String]);
        return nil;
    }
    return lib;
}

static int run_gpu_batch(id<MTLDevice> device, id<MTLLibrary> lib, id<MTLCommandQueue> queue,
                         uint64_t start_n, uint32_t count, uint32_t max_iters, const char *out_json) {
    NSError *err = nil;
    id<MTLFunction> fn = [lib newFunctionWithName:@"batch_lychrel_scan"];
    id<MTLComputePipelineState> pso = [device newComputePipelineStateWithFunction:fn error:&err];
    if (!pso) { fprintf(stderr, "PSO error: %s\n", [[err localizedDescription] UTF8String]); return 1; }

    id<MTLBuffer> outBuf = [device newBufferWithLength:(size_t)count * sizeof(uint16_t)
                                               options:MTLResourceStorageModeShared];

    double t0 = now_sec();
    /* Dispatch in chunks of 1,000,000 threads to avoid GPU watchdog timeouts */
    uint32_t chunk_sz = 1000000U;
    uint32_t tg_w = (uint32_t)pso.threadExecutionWidth * 4U;
    if (tg_w > pso.maxTotalThreadsPerThreadgroup) tg_w = (uint32_t)pso.maxTotalThreadsPerThreadgroup;

    uint16_t *outPtr = (uint16_t *)outBuf.contents;

    for (uint32_t off = 0; off < count; off += chunk_sz) {
        uint32_t cur_n = (count - off < chunk_sz) ? (count - off) : chunk_sz;
        uint64_t cur_start = start_n + off;

        id<MTLCommandBuffer> cb = [queue commandBuffer];
        id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
        [enc setComputePipelineState:pso];
        [enc setBuffer:outBuf offset:(size_t)off * sizeof(uint16_t) atIndex:0];
        [enc setBytes:&cur_start length:sizeof(uint64_t) atIndex:1];
        [enc setBytes:&cur_n length:sizeof(uint32_t) atIndex:2];
        [enc setBytes:&max_iters length:sizeof(uint32_t) atIndex:3];

        MTLSize grid = MTLSizeMake(cur_n, 1, 1);
        MTLSize tg = MTLSizeMake(tg_w, 1, 1);
        [enc dispatchThreads:grid threadsPerThreadgroup:tg];
        [enc endEncoding];
        [cb commit];
        [cb waitUntilCompleted];
    }
    double gpu_dt = now_sec() - t0;

    uint64_t candidates = 0;
    uint32_t max_delay = 0;
    uint64_t max_delay_seed = 0;
    uint64_t *hist = (uint64_t *)calloc(max_iters + 2, sizeof(uint64_t));

    for (uint32_t i = 0; i < count; i++) {
        uint16_t st = outPtr[i];
        if (st == 0) {
            candidates++;
            hist[max_iters + 1]++;
        } else {
            hist[st]++;
            if (st > max_delay) {
                max_delay = st;
                max_delay_seed = start_n + i;
            }
        }
    }
    double tot_dt = now_sec() - t0;

    printf("METAL_BATCH device=\"%s\" range=[%llu..%llu] max_iters=%u gpu_time=%.4fs total_time=%.4fs throughput=%.2f Mseeds/s candidates=%llu (%.4f%%) max_delay=%u (seed=%llu)\n",
           [[device name] UTF8String],
           (unsigned long long)start_n, (unsigned long long)(start_n + count - 1),
           max_iters, gpu_dt, tot_dt, (double)count / (gpu_dt * 1e6),
           (unsigned long long)candidates, 100.0 * (double)candidates / (double)count,
           max_delay, (unsigned long long)max_delay_seed);

    if (out_json) {
        FILE *fp = fopen(out_json, "w");
        if (fp) {
            fprintf(fp, "{\"device\":\"%s\",\"start\":%llu,\"count\":%u,\"max_iters\":%u,\"gpu_time_sec\":%.5f,\"total_time_sec\":%.5f,\"throughput_Mseeds_s\":%.3f,\"candidates\":%llu,\"max_delay_steps\":%u,\"max_delay_seed\":%llu,\"delay_hist\":[",
                    [[device name] UTF8String],
                    (unsigned long long)start_n, count, max_iters, gpu_dt, tot_dt,
                    (double)count / (gpu_dt * 1e6),
                    (unsigned long long)candidates, max_delay, (unsigned long long)max_delay_seed);
            for (uint32_t k = 0; k <= max_iters + 1; k++) {
                fprintf(fp, "%llu%s", (unsigned long long)hist[k], k <= max_iters ? "," : "");
            }
            fprintf(fp, "]}\n");
            fclose(fp);
        }
    }
    free(hist);
    return 0;
}

static int run_gpu_single_steps(id<MTLDevice> device, id<MTLLibrary> lib, id<MTLCommandQueue> queue,
                                uint32_t *init_limbs, uint32_t init_len, uint32_t init_top_r,
                                uint32_t max_limbs, uint32_t nsteps, uint32_t block_size,
                                const char *label) {
    NSError *err = nil;
    id<MTLComputePipelineState> pso1 = [device newComputePipelineStateWithFunction:[lib newFunctionWithName:@"single_seed_add_phase1"] error:&err];
    id<MTLComputePipelineState> pso2 = [device newComputePipelineStateWithFunction:[lib newFunctionWithName:@"single_seed_carry_scan"] error:&err];
    id<MTLComputePipelineState> pso3 = [device newComputePipelineStateWithFunction:[lib newFunctionWithName:@"single_seed_fixup"] error:&err];
    id<MTLComputePipelineState> pso4 = [device newComputePipelineStateWithFunction:[lib newFunctionWithName:@"single_seed_check_pal"] error:&err];
    if (!pso1 || !pso2 || !pso3 || !pso4) { fprintf(stderr, "Failed to build single-seed PSOs\n"); return 1; }

    uint32_t max_blocks = (max_limbs + block_size - 1) / block_size + 2;
    id<MTLBuffer> bufA = [device newBufferWithLength:(size_t)max_limbs * sizeof(uint32_t) options:MTLResourceStorageModeShared];
    id<MTLBuffer> bufB = [device newBufferWithLength:(size_t)max_limbs * sizeof(uint32_t) options:MTLResourceStorageModeShared];
    id<MTLBuffer> bufGen = [device newBufferWithLength:max_blocks options:MTLResourceStorageModeShared];
    id<MTLBuffer> bufProp = [device newBufferWithLength:max_blocks options:MTLResourceStorageModeShared];
    id<MTLBuffer> bufCin = [device newBufferWithLength:max_blocks options:MTLResourceStorageModeShared];
    id<MTLBuffer> bufMeta = [device newBufferWithLength:2 * sizeof(uint32_t) options:MTLResourceStorageModeShared];

    memset(bufA.contents, 0, (size_t)max_limbs * sizeof(uint32_t));
    memcpy(bufA.contents, init_limbs, (size_t)init_len * sizeof(uint32_t));

    uint32_t len = init_len;
    uint32_t top_r = init_top_r;
    uint64_t total_limbs = 0;

    double t0 = now_sec();
    for (uint32_t step = 1; step <= nsteps; step++) {
        total_limbs += len;
        uint32_t num_blocks = (len + block_size - 1) / block_size;
        StepParams sp = { len, top_r, block_size, num_blocks };

        id<MTLCommandBuffer> cb = [queue commandBuffer];
        id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];

        /* Phase 1: Parallel block reverse-add */
        [enc setComputePipelineState:pso1];
        [enc setBuffer:bufA offset:0 atIndex:0];
        [enc setBuffer:bufB offset:0 atIndex:1];
        [enc setBuffer:bufGen offset:0 atIndex:2];
        [enc setBuffer:bufProp offset:0 atIndex:3];
        [enc setBytes:&sp length:sizeof(StepParams) atIndex:4];
        [enc dispatchThreads:MTLSizeMake(num_blocks, 1, 1)
       threadsPerThreadgroup:MTLSizeMake(num_blocks < 256 ? num_blocks : 256, 1, 1)];

        /* Phase 2: Carry prefix scan */
        [enc setComputePipelineState:pso2];
        [enc setBuffer:bufGen offset:0 atIndex:0];
        [enc setBuffer:bufProp offset:0 atIndex:1];
        [enc setBuffer:bufCin offset:0 atIndex:2];
        [enc setBuffer:bufMeta offset:0 atIndex:3];
        [enc setBytes:&sp length:sizeof(StepParams) atIndex:4];
        [enc dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];

        /* Phase 3: Parallel carry fixup */
        [enc setComputePipelineState:pso3];
        [enc setBuffer:bufB offset:0 atIndex:0];
        [enc setBuffer:bufCin offset:0 atIndex:1];
        [enc setBytes:&sp length:sizeof(StepParams) atIndex:2];
        [enc dispatchThreads:MTLSizeMake(num_blocks, 1, 1)
       threadsPerThreadgroup:MTLSizeMake(num_blocks < 256 ? num_blocks : 256, 1, 1)];

        [enc endEncoding];
        [cb commit];
        [cb waitUntilCompleted];

        /* Update length & top_r from unified memory (zero-copy on Apple Silicon!) */
        uint32_t *dstPtr = (uint32_t *)bufB.contents;
        uint32_t *metaPtr = (uint32_t *)bufMeta.contents;
        if (top_r == 9U) {
            if (metaPtr[0] != 0U) {
                dstPtr[len] = 1U;
                len += 1U;
                top_r = 1U;
            }
        } else {
            if (dstPtr[len - 1] >= POW10[top_r]) {
                top_r += 1U;
            }
        }

        /* Swap buffers */
        id<MTLBuffer> sw = bufA;
        bufA = bufB;
        bufB = sw;
    }
    double dt = now_sec() - t0;

    uint64_t final_digits = (uint64_t)(len - 1) * 9ULL + top_r;
    uint64_t h = fnv1a_limbs((const uint32_t *)bufA.contents, len);
    double gdig_s = (double)total_limbs * 9.0 / (dt * 1e9);

    printf("METAL_SINGLE [%s] device=\"%s\" steps=%u final_digits=%llu block_size=%u elapsed=%.4fs throughput=%.3f Gdig/s hash=%016llx\n",
           label, [[device name] UTF8String], nsteps, (unsigned long long)final_digits,
           block_size, dt, gdig_s, (unsigned long long)h);
    return 0;
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc < 3) {
            fprintf(stderr, "Usage:\n");
            fprintf(stderr, "  %s <metal_path> batch <start> <count> <max_iters> [out.json]\n", argv[0]);
            fprintf(stderr, "  %s <metal_path> verify196 <steps>\n", argv[0]);
            fprintf(stderr, "  %s <metal_path> bench_single <digits_millions> <steps> [block_size]\n", argv[0]);
            return 1;
        }
        const char *metal_path = argv[1];
        const char *mode = argv[2];

        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device) { fprintf(stderr, "No Metal GPU device available.\n"); return 1; }
        id<MTLLibrary> lib = load_metal_library(device, metal_path);
        if (!lib) return 1;
        id<MTLCommandQueue> queue = [device newCommandQueue];

        if (strcmp(mode, "batch") == 0 && argc >= 6) {
            uint64_t start_n = strtoull(argv[3], NULL, 10);
            uint32_t count = (uint32_t)strtoul(argv[4], NULL, 10);
            uint32_t max_iters = (uint32_t)strtoul(argv[5], NULL, 10);
            const char *out_json = argc >= 7 ? argv[6] : NULL;
            return run_gpu_batch(device, lib, queue, start_n, count, max_iters, out_json);
        } else if (strcmp(mode, "verify196") == 0 && argc >= 4) {
            uint32_t steps = (uint32_t)strtoul(argv[3], NULL, 10);
            uint32_t seed_limb[1] = { 196U };
            uint32_t max_limbs = (uint32_t)(steps * 0.5 / 9.0) + 128U;
            return run_gpu_single_steps(device, lib, queue, seed_limb, 1, 3, max_limbs, steps, 64, "verify196");
        } else if (strcmp(mode, "bench_single") == 0 && argc >= 5) {
            double dm = atof(argv[3]);
            uint32_t steps = (uint32_t)strtoul(argv[4], NULL, 10);
            uint32_t bs = argc >= 6 ? (uint32_t)strtoul(argv[5], NULL, 10) : 256U;
            uint32_t init_limbs_n = (uint32_t)((dm * 1e6) / 9.0);
            if (init_limbs_n < 10) init_limbs_n = 10;
            uint32_t max_limbs = init_limbs_n + steps + 64;
            uint32_t *init_limbs = (uint32_t *)malloc((size_t)init_limbs_n * sizeof(uint32_t));
            uint64_t rng = 0x196196196196196ULL;
            for (uint32_t i = 0; i < init_limbs_n; i++) {
                rng = rng * 6364136223846793005ULL + 1442695040888963407ULL;
                init_limbs[i] = (uint32_t)((rng >> 32) % BASE);
            }
            if (init_limbs[init_limbs_n - 1] < 100000000U) init_limbs[init_limbs_n - 1] += 100000000U;
            char lbl[64];
            snprintf(lbl, sizeof(lbl), "%.1fM_digits", dm);
            int rc = run_gpu_single_steps(device, lib, queue, init_limbs, init_limbs_n, 9, max_limbs, steps, bs, lbl);
            free(init_limbs);
            return rc;
        }
        return 1;
    }
}
