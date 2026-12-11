#include <metal_stdlib>
using namespace metal;

constant uint BASE = 1000000000u;
constant uint POW10[10] = {
    1u, 10u, 100u, 1000u, 10000u, 100000u,
    1000000u, 10000000u, 100000000u, 1000000000u
};

inline uint rev3(uint x) {
    uint a = x / 100u;
    uint rem = x - a * 100u;
    uint b = rem / 10u;
    uint c = rem - b * 10u;
    return c * 100u + b * 10u + a;
}

inline uint rev9(uint x) {
    uint hi = x / 1000000u;
    uint rem = x - hi * 1000000u;
    uint mid = rem / 1000u;
    uint lo = rem - mid * 1000u;
    return rev3(lo) * 1000000u + rev3(mid) * 1000u + rev3(hi);
}

/*
 * Kernel 1: Massive Parallel Batch Lychrel Scanner
 * Each GPU thread tests one starting integer n = start_n + tid
 * up to max_iters iterations using base-10^9 limbs in thread-private memory.
 * Output: steps to palindrome (1..max_iters), or 0 if Lychrel candidate (> max_iters).
 */
kernel void batch_lychrel_scan(
    device uint16_t *out_steps      [[buffer(0)]],
    constant ulong &start_n         [[buffer(1)]],
    constant uint &count            [[buffer(2)]],
    constant uint &max_iters        [[buffer(3)]],
    uint tid [[thread_position_in_grid]]
) {
    if (tid >= count) return;

    ulong n = start_n + (ulong)tid;
    /* Up to 26 limbs = 234 decimal digits (supports >520 iterations safely) */
    uint a[26];
    uint tmp[26];

    uint len = 0;
    uint top_r = 0;
    {
        ulong v = n;
        if (v == 0) {
            a[0] = 0;
            len = 1;
            top_r = 1;
        } else {
            while (v > 0) {
                a[len++] = (uint)(v % BASE);
                v /= BASE;
            }
            uint tv = a[len - 1];
            top_r = 0;
            while (tv > 0) { top_r++; tv /= 10u; }
        }
    }

    uint16_t result = 0;
    for (uint step = 1; step <= max_iters; step++) {
        uint carry = 0;
        if (top_r == 9u) {
            for (uint j = 0; j < len; j++) {
                uint rv = rev9(a[len - 1u - j]);
                uint sum = a[j] + rv + carry;
                if (sum >= BASE) { sum -= BASE; carry = 1u; }
                else { carry = 0u; }
                tmp[j] = sum;
            }
            if (carry) {
                if (len >= 25u) { result = 0; break; }
                tmp[len] = 1u;
                len++;
                top_r = 1u;
            }
        } else {
            uint top_pow = POW10[top_r];
            uint comp_pow = POW10[9u - top_r];
            uint r_cur = rev9(a[len - 1u]);
            for (uint j = 0; j + 1u < len; j++) {
                uint q = len - 1u - j;
                uint r_prev = rev9(a[q - 1u]);
                uint rv = (r_cur / comp_pow) + (r_prev % comp_pow) * top_pow;
                uint sum = a[j] + rv + carry;
                if (sum >= BASE) { sum -= BASE; carry = 1u; }
                else { carry = 0u; }
                tmp[j] = sum;
                r_cur = r_prev;
            }
            uint rv_last = r_cur / comp_pow;
            uint sum_last = a[len - 1u] + rv_last + carry;
            tmp[len - 1u] = sum_last;
            if (sum_last >= top_pow) {
                top_r++;
            }
        }

        for (uint j = 0; j < len; j++) a[j] = tmp[j];

        /* O(1) expected-time palindrome check */
        bool is_pal = true;
        if (top_r == 9u) {
            uint half_len = (len + 1u) / 2u;
            for (uint j = 0; j < half_len; j++) {
                if (a[j] != rev9(a[len - 1u - j])) { is_pal = false; break; }
            }
        } else {
            uint top_pow = POW10[top_r];
            uint comp_pow = POW10[9u - top_r];
            uint half_len = (len + 1u) / 2u;
            uint r_cur = rev9(a[len - 1u]);
            for (uint j = 0; j < half_len; j++) {
                uint q = len - 1u - j;
                uint r_prev = (q > 0u) ? rev9(a[q - 1u]) : 0u;
                uint rv = (r_cur / comp_pow) + (r_prev % comp_pow) * top_pow;
                if (a[j] != rv) { is_pal = false; break; }
                r_cur = r_prev;
            }
        }
        if (is_pal) {
            result = (uint16_t)step;
            break;
        }
    }
    out_steps[tid] = result;
}

/*
 * Kernel 2A: Parallel Single-Seed BigInt Reverse-and-Add — Phase 1
 * Computes local block addition a[j] + rev(a)[j] for block g of size block_size limbs.
 * Outputs partial sums into dst[j], plus per-block generate/propagate flags.
 */
struct StepParams {
    uint len;
    uint top_r;
    uint block_size;
    uint num_blocks;
};

kernel void single_seed_add_phase1(
    device const uint *a            [[buffer(0)]],
    device uint *dst                [[buffer(1)]],
    device uchar *block_gen         [[buffer(2)]],
    device uchar *block_prop        [[buffer(3)]],
    constant StepParams &p          [[buffer(4)]],
    uint g [[thread_position_in_grid]]
) {
    if (g >= p.num_blocks) return;

    uint j_start = g * p.block_size;
    uint j_end = min(j_start + p.block_size, p.len);
    uint len = p.len;
    uint r = p.top_r;

    uint carry = 0;
    bool all_max = true;

    if (r == 9u) {
        for (uint j = j_start; j < j_end; j++) {
            uint rv = rev9(a[len - 1u - j]);
            uint sum = a[j] + rv + carry;
            if (sum >= BASE) { sum -= BASE; carry = 1u; }
            else { carry = 0u; }
            dst[j] = sum;
            if (sum != BASE - 1u) all_max = false;
        }
    } else {
        uint top_pow = POW10[r];
        uint comp_pow = POW10[9u - r];
        uint q0 = len - 1u - j_start;
        uint r_cur = rev9(a[q0]);
        for (uint j = j_start; j < j_end; j++) {
            uint q = len - 1u - j;
            uint r_prev = (q > 0u) ? rev9(a[q - 1u]) : 0u;
            uint rv = (r_cur / comp_pow) + (r_prev % comp_pow) * top_pow;
            uint sum = a[j] + rv + carry;
            if (j + 1u < len) {
                if (sum >= BASE) { sum -= BASE; carry = 1u; }
                else { carry = 0u; }
                dst[j] = sum;
                if (sum != BASE - 1u) all_max = false;
            } else {
                /* Top limb: carry out is checked after phase 2 against top_pow */
                dst[j] = sum;
                carry = 0u;
                all_max = false;
            }
            r_cur = r_prev;
        }
    }

    block_gen[g] = (uchar)carry;
    block_prop[g] = (uchar)(all_max ? 1u : 0u);
}

/*
 * Kernel 2B: Parallel Carry Prefix Scan (single threadgroup for up to 65536 blocks = 16M limbs = 150M digits!)
 */
kernel void single_seed_carry_scan(
    device const uchar *block_gen   [[buffer(0)]],
    device const uchar *block_prop  [[buffer(1)]],
    device uchar *block_cin         [[buffer(2)]],
    device uint *meta_out           [[buffer(3)]], /* [0]=carry_out_all, [1]=pal_mismatch_flag */
    constant StepParams &p          [[buffer(4)]],
    uint tid [[thread_position_in_grid]]
) {
    if (tid != 0) return;
    uchar c = 0;
    for (uint g = 0; g < p.num_blocks; g++) {
        block_cin[g] = c;
        c = block_gen[g] | (block_prop[g] & c);
    }
    meta_out[0] = (uint)c;
    meta_out[1] = 0u;
}

/*
 * Kernel 2C: Parallel Carry Fixup
 */
kernel void single_seed_fixup(
    device uint *dst                [[buffer(0)]],
    device const uchar *block_cin   [[buffer(1)]],
    constant StepParams &p          [[buffer(2)]],
    uint g [[thread_position_in_grid]]
) {
    if (g >= p.num_blocks) return;
    uint c = (uint)block_cin[g];
    if (c == 0u) return;

    uint j_start = g * p.block_size;
    uint j_end = min(j_start + p.block_size, p.len);

    for (uint j = j_start; j < j_end && c != 0u; j++) {
        if (j + 1u == p.len && p.top_r < 9u) {
            dst[j] += c;
            c = 0u;
        } else {
            uint v = dst[j] + c;
            if (v >= BASE) {
                dst[j] = v - BASE;
                c = 1u;
            } else {
                dst[j] = v;
                c = 0u;
            }
        }
    }
}

/*
 * Kernel 2D: Parallel Palindrome Verification on dst
 */
kernel void single_seed_check_pal(
    device const uint *dst          [[buffer(0)]],
    device atomic_uint *mismatch    [[buffer(1)]],
    constant uint &len              [[buffer(2)]],
    constant uint &top_r            [[buffer(3)]],
    uint j [[thread_position_in_grid]]
) {
    uint half_len = (len + 1u) / 2u;
    if (j >= half_len) return;
    if (atomic_load_explicit(mismatch, memory_order_relaxed) != 0u) return;

    uint rv;
    if (top_r == 9u) {
        rv = rev9(dst[len - 1u - j]);
    } else {
        uint top_pow = POW10[top_r];
        uint comp_pow = POW10[9u - top_r];
        uint q = len - 1u - j;
        uint r_cur = rev9(dst[q]);
        uint r_prev = (q > 0u) ? rev9(dst[q - 1u]) : 0u;
        rv = (r_cur / comp_pow) + (r_prev % comp_pow) * top_pow;
    }
    if (dst[j] != rv) {
        atomic_store_explicit(mismatch, 1u, memory_order_relaxed);
    }
}
