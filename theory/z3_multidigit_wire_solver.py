#!/usr/bin/env python3
"""
Z3 Bit-Vector (QF_BV) Middle-Block Closure Solver for General k-Digit Periodic Wires (k >= 1).

Given ANY outer carry-transducer cycle (P0, U0, V0, S0) of wire width k = |U0| = |V0| >= 1
in base b, extracts the exact n-independent boundary schedule (ovf[t], cR[t], cM[t], u_in[t])
for full period P (with total overflows = 2 * delta_blocks * k), encodes the exact P-step
closure
    B_0 = M_0  --[P steps]-->  B_P = U0^{delta_blocks} · M_0 · V0^{delta_blocks}
in SMT-LIB2 (QF_BV), solves with native Z3, and independently verifies any SAT model on
W(n) = P0 · U0^n · M_0 · V0^n · S0 across multiple n in exact integer arithmetic!
"""

import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
import time

Z3_BIN = "/opt/homebrew/bin/z3"


def rev_add_with_carries(digits, b):
    n = len(digits)
    c = 0
    carries = [0] * (n + 1)
    out = [0] * n
    for i in range(n - 1, -1, -1):
        s = digits[i] + digits[n - 1 - i] + c
        out[i] = s % b
        c = s // b
        carries[i] = c
    if c:
        out = [c] + out
    return out, carries, c


def rev_add_exact(digits, b):
    n = len(digits)
    c = 0
    out = [0] * n
    for i in range(n - 1, -1, -1):
        s = digits[i] + digits[n - 1 - i] + c
        out[i] = s % b
        c = s // b
    if c:
        out = [c] + out
    return out


def extract_k_wire_schedule(b, P0, U0, V0, S0, full_p):
    """
    Extract and verify n-independent boundary schedule (ovfs, cRs, cMs, u_ins, delta_blocks)
    at the exact inner boundary of P0 · U0^n and V0^n · S0.
    """
    k = len(U0)
    L = len(P0)
    assert len(V0) == k and len(S0) == L
    n_big = max(40, (full_p // k) + 25)
    n1 = max(10, (full_p // k) + 4)
    n2 = n1 + 1

    results = []
    for n_blk in (n1, n2):
        K = L + n_blk * k
        w = P0 + U0 * n_big + [0] * 40 + V0 * n_big + S0
        ovfs, cRs, cMs, u_ins = [], [], [], []
        for t in range(full_p):
            out, carries, ovf = rev_add_with_carries(w, b)
            cRs.append(carries[len(w) - K])
            cMs.append(carries[K])
            u_ins.append(out[K] if ovf else -1)
            ovfs.append(ovf)
            w = out
        tot_ovf = sum(ovfs)
        if tot_ovf == 0 or tot_ovf % (2 * k) != 0:
            raise ValueError(f"tot_ovf={tot_ovf} is not a positive multiple of 2k={2*k}")
        delta = tot_ovf // 2
        db = delta // k
        exp_L = P0 + U0 * (n_blk + db)
        exp_R = V0 * (n_blk + db) + S0
        assert w[:len(exp_L)] == exp_L, "Left wire invariance failed!"
        assert w[-len(exp_R):] == exp_R, "Right wire invariance failed!"
        results.append((ovfs, cRs, cMs, u_ins, db))

    assert results[0] == results[1], "Boundary schedule is NOT n-independent!"
    return results[0]


def verify_full_family_exact(b, P0, U0, V0, S0, M0, full_p, delta_blocks):
    for n in (1, 2, 3, 5, 8):
        w0 = P0 + U0 * n + M0 + V0 * n + S0
        w = list(w0)
        for step in range(full_p):
            if w == w[::-1]:
                return False, f"Palindrome at n={n}, step={step}"
            w = rev_add_exact(w, b)
        target = P0 + U0 * (n + delta_blocks) + M0 + V0 * (n + delta_blocks) + S0
        if w != target:
            return False, f"Closure mismatch at n={n}: len {len(w)} vs {len(target)}"
    return True, "VERIFIED_ALL_TEST_N"


def solve_k_wire_z3(b, P0, U0, V0, S0, full_p, mlen, timeout_s=30, schedule=None):
    if schedule is None:
        schedule = extract_k_wire_schedule(b, P0, U0, V0, S0, full_p)
    ovfs, cRs, cMs, u_ins, db = schedule
    k = len(U0)
    delta = db * k

    bw = (2 * b).bit_length()

    def bv(val):
        return f"(_ bv{val} {bw})"

    lines = [
        "(set-logic QF_BV)",
        "(set-option :produce-models true)",
    ]
    N = [mlen]
    for t in range(full_p):
        N.append(N[-1] + ovfs[t])
    assert N[full_p] == mlen + 2 * delta

    for t in range(full_p + 1):
        for j in range(N[t]):
            lines.append(f"(declare-const B_{t}_{j} (_ BitVec {bw}))")
            lines.append(f"(assert (bvult B_{t}_{j} {bv(b)}))")

    for t in range(full_p):
        for j in range(N[t] + 1):
            lines.append(f"(declare-const C_{t}_{j} (_ BitVec {bw}))")
        lines.append(f"(assert (= C_{t}_{N[t]} {bv(cRs[t])}))")
        lines.append(f"(assert (= C_{t}_0 {bv(cMs[t])}))")
        if ovfs[t] == 1:
            lines.append(f"(assert (= B_{t+1}_0 {bv(u_ins[t])}))")
        for j in range(N[t]):
            mj = N[t] - 1 - j
            s_expr = f"(bvadd B_{t}_{j} (bvadd B_{t}_{mj} C_{t}_{j+1}))"
            ge_b = f"(bvuge {s_expr} {bv(b)})"
            dst = f"B_{t+1}_{j + ovfs[t]}"
            lines.append(f"(assert (= C_{t}_{j} (ite {ge_b} {bv(1)} {bv(0)})))")
            lines.append(f"(assert (= {dst} (ite {ge_b} (bvsub {s_expr} {bv(b)}) {s_expr})))")

    target_L = U0 * db
    target_R = V0 * db
    for j in range(delta):
        lines.append(f"(assert (= B_{full_p}_{j} {bv(target_L[j])}))")
    for j in range(mlen):
        lines.append(f"(assert (= B_{full_p}_{delta + j} B_0_{j}))")
    for j in range(delta):
        lines.append(f"(assert (= B_{full_p}_{delta + mlen + j} {bv(target_R[j])}))")

    lines.append("(check-sat)")
    if mlen > 0:
        vars_m0 = " ".join(f"B_0_{j}" for j in range(mlen))
        lines.append(f"(get-value ({vars_m0}))")

    smt = "\n".join(lines) + "\n"
    with tempfile.NamedTemporaryFile("w", suffix=".smt2", delete=False) as tf:
        tf.write(smt)
        tf_path = tf.name

    t0 = time.time()
    try:
        proc = subprocess.run(
            [Z3_BIN, f"-T:{timeout_s}", tf_path],
            capture_output=True, text=True, timeout=timeout_s + 5
        )
        dt = time.time() - t0
        out = proc.stdout.strip()
        if out.startswith("sat"):
            vals = {}
            for m in re.finditer(r"\(B_0_(\d+)\s+#x([0-9a-fA-F]+)\)", out):
                vals[int(m.group(1))] = int(m.group(2), 16)
            for m in re.finditer(r"\(B_0_(\d+)\s+#b([01]+)\)", out):
                vals[int(m.group(1))] = int(m.group(2), 2)
            M0 = [vals[j] for j in range(mlen)]
            return "SAT", M0, dt
        elif out.startswith("unsat"):
            return "UNSAT", None, dt
        else:
            return "UNKNOWN", out[:120], dt
    finally:
        os.unlink(tf_path)


def parse_digits(s):
    if "," in s:
        return [int(x) for x in s.split(",") if x.strip()]
    return [int(ch) for ch in s.strip()]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", type=int, required=True)
    ap.add_argument("--P", required=True)
    ap.add_argument("--U", required=True)
    ap.add_argument("--V", required=True)
    ap.add_argument("--S", required=True)
    ap.add_argument("--full-p", type=int, required=True)
    ap.add_argument("--min-m", type=int, default=0)
    ap.add_argument("--max-m", type=int, default=30)
    ap.add_argument("--timeout", type=int, default=20)
    args = ap.parse_args()

    P0 = parse_digits(args.P)
    U0 = parse_digits(args.U)
    V0 = parse_digits(args.V)
    S0 = parse_digits(args.S)

    sched = extract_k_wire_schedule(args.base, P0, U0, V0, S0, args.full_p)
    ovfs, cRs, cMs, u_ins, db = sched
    print(f"VERIFIED WIRE: b={args.base} k={len(U0)} full_p={args.full_p} delta_blocks={db} delta_digits={db*len(U0)}")
    sys.stdout.flush()

    for mlen in range(args.min_m, args.max_m + 1):
        status, model, dt = solve_k_wire_z3(
            args.base, P0, U0, V0, S0, args.full_p, mlen,
            timeout_s=args.timeout, schedule=sched
        )
        print(f"  mlen={mlen:2d}: {status:7s} ({dt:.3f}s)" + (f" M={model}" if status == "SAT" else ""))
        sys.stdout.flush()
        if status == "SAT":
            ok, msg = verify_full_family_exact(args.base, P0, U0, V0, S0, model, args.full_p, db)
            print(f"  >>> EXACT FULL-FAMILY VERIFY: {ok} ({msg})")
            sys.stdout.flush()
            if ok:
                break


if __name__ == "__main__":
    main()
