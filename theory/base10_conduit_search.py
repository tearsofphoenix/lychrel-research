#!/usr/bin/env python3
"""
Pillar 4D: Decoupled Outer-Block Carry-Conduit Cycle Search for Base 10 vs Proven Bases.

In ANY paired-wire Lychrel template of the form:
    W(n) = P · w_L^n · M · w_R^n · S    where w_L + w_R = b - 1, |P| = |S| = L,
the outer block (P, S) evolves independently of M up to the 1-bit wire carry c_in in {0, 1}
exiting the left wire into P (which also determines whether w_L/w_R flip!).

When step t does NOT overflow MSB (P + rev(S) + c_in < b^L):
    P' = P + rev(S) + c_in
    S' = (S + rev(P)) mod b^L
    c_right = (S + rev(P)) // b^L   (carry into the right wire)
When step t DOES overflow MSB (P + rev(S) + c_in >= b^L):
    The number gains 1 leading digit '1' and shifts pairing by 1 digit!
    Specifically, the lowest digit of P drops into the wire, while '1' becomes new MSB of P,
    and one digit from the right wire enters the MSB of S (with carry)!

This script tests whether ANY length-L (L = 1, 2) decoupled outer-block cycle with
1-bit carry schedules exists in base 10 vs bases 2, 4, 8, 16 for periods p = 2, 4, 6!
"""

import json
import time
from typing import List, Tuple, Set


def rev_fixed(val: int, L: int, b: int) -> int:
    r = 0
    for _ in range(L):
        r = r * b + (val % b)
        val //= b
    return r


def step_outer(P: int, S: int, wL: int, wR: int, c_mid: int, L: int, b: int) -> Tuple[int, int, int, int, int]:
    """
    Exact 1-step transition of outer block (P, S) adjacent to infinite wire (wL^n, wR^n)
    with wL + wR = b - 1 and c_mid in {0, 1} entering the left wire from the middle!
    Returns (P_next, S_next, wL_next, wR_next, overflow_flag).
    """
    B = b ** L
    # Right side: S + rev(P)
    s_sum = S + rev_fixed(P, L, b)
    c_right = 1 if s_sum >= B else 0
    S_raw = s_sum - (B if c_right else 0)
    # Right wire (wR + wL + c_right = b-1 + c_right):
    wR_out = 0 if c_right == 1 else (b - 1)

    # Left wire (wL + wR + c_mid = b-1 + c_mid):
    wL_out = 0 if c_mid == 1 else (b - 1)
    c_left = c_mid

    # Left side: P + rev(S) + c_left
    p_sum = P + rev_fixed(S, L, b) + c_left
    overflow = 1 if p_sum >= B else 0

    if not overflow:
        return p_sum, S_raw, wL_out, wR_out, 0
    else:
        # Overflow! Total number has leading '1' + (p_sum - B) + wL_out^n ... wR_out^n + S_raw.
        # Keep window size L at MSB and LSB:
        # New P_next is top L digits of [1, (p_sum - B)]:
        #   i.e., p_sum // b! (And lowest digit p_sum % b MUST equal wL_out to absorb cleanly into the left wire!)
        # Wait: for general shift, if lowest digit != wL_out, wire absorbs only if p_sum % b == wL_out
        # (unless window L grows by 1 — we track pure fixed-L absorption first!).
        # Actually, if we shift the L-digit boundary right by 1 on P, P's low digit enters the wire
        # ONLY if (p_sum % b) == wL_out; otherwise L effectively increases by 1!
        P_next = p_sum // b
        # On the right side, S stays the bottom L digits S_raw (since length grew at the MSB!).
        return P_next, S_raw, wL_out, wR_out, 1


def search_fixed_L_outer_cycles(b: int, L: int, max_period: int = 6):
    """
    Search for pure fixed-width-L outer-block cycles (P, S) with wire (0, b-1) or (b-1, 0)
    where every overflow step absorbs cleanly into the wire ((p_sum % b) == wL_out),
    with at least 1 overflow step and non-palindromic outer block on at least 1 step.
    """
    B = b ** L
    min_P = b ** (L - 1)
    hits = []

    # To keep runtime fast for b=10, L=2 (90 * 100 = 9000 states), run BFS/DFS for period <= max_period!
    # Wait: for each (P0, S0, wL0) with wL0 in {0, b-1}, try all carry schedules c_mid in {0,1}^p!
    # Pruning: at each step, if overflow occurs and (p_sum % b) != wL_out, PRUNE immediately!
    for wL0 in (0, b - 1):
        wR0 = (b - 1) - wL0
        for P0 in range(min_P, B):
            for S0 in range(0, B):
                # DFS over carry bits up to max_period
                stack = [(P0, S0, wL0, wR0, 0, 0, False)]  # (P, S, wL, wR, depth, overflows, any_nonpal)
                while stack:
                    P, S, wL, wR, dep, ovf, nonpal = stack.pop()
                    if dep > 0 and P == P0 and S == S0 and wL == wL0 and ovf > 0 and nonpal:
                        hits.append({
                            "P0": P0, "S0": S0, "wL0": wL0,
                            "period": dep, "overflows": ovf
                        })
                        if len(hits) >= 20:
                            return hits
                        continue
                    if dep >= max_period:
                        continue
                    # Check if current outer block is non-palindromic (P != rev(S))
                    cur_nonpal = nonpal or (P != rev_fixed(S, L, b))
                    for c_mid in (0, 1):
                        # Check clean absorption on overflow
                        p_sum = P + rev_fixed(S, L, b) + c_mid
                        wL_out = 0 if c_mid == 1 else (b - 1)
                        if p_sum >= B:
                            if (p_sum % b) != wL_out:
                                continue  # Cannot stay width L!
                        Pn, Sn, wLn, wRn, ov = step_outer(P, S, wL, wR, c_mid, L, b)
                        # Require wire to remain complementary (wLn + wRn == b-1) — i.e., c_right != c_mid!
                        if wLn + wRn != b - 1:
                            continue
                        stack.append((Pn, Sn, wLn, wRn, dep + 1, ovf + ov, cur_nonpal))
    return hits


def main():
    t0 = time.time()
    print("=== Decoupled Outer-Block Carry-Conduit Cycle Search (Fixed Width L, Clean Wire Absorption) ===")
    results = {}
    for b in [2, 4, 6, 8, 10, 11, 16]:
        results[str(b)] = {}
        for L in [1, 2]:
            if b >= 11 and L == 2:
                # 11^2 = 121 -> ~13,310 states, still super fast! Skip 16 L=2 (65k states)
                if b > 12:
                    continue
            max_p = 6 if (b <= 10 or L == 1) else 4
            hits = search_fixed_L_outer_cycles(b, L, max_period=max_p)
            results[str(b)][f"L={L}_p<={max_p}"] = len(hits)
            sample = hits[0] if hits else None
            print(f"  base={b:2d}, L={L}, p<={max_p}: {len(hits):2d} clean outer-block cycles found"
                  + (f"  (e.g. P0={sample['P0']}, S0={sample['S0']}, p={sample['period']}, ovf={sample['overflows']})" if sample else ""))

    out_path = "/Users/isaac/workspace/AI/lychrel/theory/results/outer_conduit_obstruction.json"
    with open(out_path, "w") as f:
        json.dump({"elapsed_sec": round(time.time() - t0, 2), "results": results}, f, indent=2)
    print(f"\nFinished in {time.time() - t0:.2f}s. Saved to {out_path}")


if __name__ == "__main__":
    main()
