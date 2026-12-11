#!/usr/bin/env python3
"""
Formal Symbolic Prover & Automated Discovery of Lychrel Numbers Across Bases b >= 2.

Proves existence of Lychrel numbers in base b via exact finite-state carry-transducer
reduction on parameterized digit strings W(m) = seg_0 · seg_1 · ... · seg_k,
showing rigorously that:
  1. T_b^p(W(m)) == W(m + delta) for ALL integers m >= m0 (with delta >= 1), and
  2. T_b^j(W(m)) is non-palindromic for ALL 0 <= j < p and ALL m >= m0.
"""

from dataclasses import dataclass
from typing import List, Tuple, Optional, Dict
import json
import os


def to_base(n: int, b: int) -> List[int]:
    """Return MSB-first list of digits of n in base b."""
    if n == 0:
        return [0]
    ds = []
    while n > 0:
        ds.append(n % b)
        n //= b
    ds.reverse()
    return ds


def from_base(ds: List[int], b: int) -> int:
    v = 0
    for d in ds:
        v = v * b + d
    return v


def rev_add_digits(ds: List[int], b: int) -> List[int]:
    """Compute T_b(ds) = ds + rev(ds) on MSB-first digit list."""
    n = len(ds)
    out = [0] * n
    c = 0
    for i in range(n - 1, -1, -1):
        s = ds[i] + ds[n - 1 - i] + c
        if s >= b:
            out[i] = s - b
            c = 1
        else:
            out[i] = s
            c = 0
    if c:
        return [1] + out
    return out


def is_pal(ds: List[int]) -> bool:
    return ds == ds[::-1]


# ==============================================================================
# Symbolic Parameterized Digit String (MSB-first)
# A SymbolicString is a sequence of segments:
#   - Constant segment: ('C', (d0, d1, ...))
#   - Repeat segment:   ('R', unit_tuple, a, c) representing unit^(a*m + c)
#                       where a >= 1 and a*m + c >= 0 for m >= m0.
# ==============================================================================

@dataclass(frozen=True)
class Seg:
    kind: str                 # 'C' or 'R'
    unit: Tuple[int, ...]     # digit tuple (MSB-first)
    a: int = 0                # coefficient of m (0 for 'C', >=1 for 'R')
    c: int = 0                # constant offset (len(unit) ignored for 'C')

    def length_affine(self) -> Tuple[int, int]:
        """Return (coeff_m, const) of total digit length."""
        if self.kind == 'C':
            return (0, len(self.unit))
        L = len(self.unit)
        return (self.a * L, self.c * L)

    def eval(self, m: int) -> List[int]:
        if self.kind == 'C':
            return list(self.unit)
        cnt = self.a * m + self.c
        assert cnt >= 0, f"Negative repeat count {cnt} at m={m}"
        return list(self.unit) * cnt

    def reversed(self) -> 'Seg':
        return Seg(self.kind, self.unit[::-1], self.a, self.c)


def normalize_sym(segs: List[Seg], m0: int = 2) -> List[Seg]:
    """Canonicalize a symbolic string (merge adjacent constants, pull out negative offsets,
    merge identical adjacent repeat units, absorb matching boundary digits into repeats)."""
    # First expand any negative offset c by borrowing from nothing? No, require valid at m0
    # Flatten empty segments and merge adjacent constants
    out: List[Seg] = []
    for s in segs:
        if s.kind == 'C':
            if not s.unit:
                continue
            if out and out[-1].kind == 'C':
                out[-1] = Seg('C', out[-1].unit + s.unit)
            else:
                out.append(s)
        else:
            if s.a == 0:
                if s.c > 0:
                    u = s.unit * s.c
                    if out and out[-1].kind == 'C':
                        out[-1] = Seg('C', out[-1].unit + u)
                    else:
                        out.append(Seg('C', u))
                continue
            # Merge adjacent repeats with identical unit
            if out and out[-1].kind == 'R' and out[-1].unit == s.unit:
                out[-1] = Seg('R', s.unit, out[-1].a + s.a, out[-1].c + s.c)
            else:
                out.append(s)

    # Canonicalize: absorb matching suffix of preceding constant and prefix of following constant
    # into repeat segment (prefer pushing all matching copies into repeat c)
    changed = True
    while changed:
        changed = False
        i = 0
        while i < len(out):
            if out[i].kind == 'R':
                u = out[i].unit
                Lu = len(u)
                # Absorb from left constant
                if i > 0 and out[i - 1].kind == 'C' and len(out[i - 1].unit) >= Lu:
                    if out[i - 1].unit[-Lu:] == u:
                        rem = out[i - 1].unit[:-Lu]
                        out[i] = Seg('R', u, out[i].a, out[i].c + 1)
                        if rem:
                            out[i - 1] = Seg('C', rem)
                        else:
                            out.pop(i - 1)
                            i -= 1
                        changed = True
                        continue
                # Absorb from right constant
                if i + 1 < len(out) and out[i + 1].kind == 'C' and len(out[i + 1].unit) >= Lu:
                    if out[i + 1].unit[:Lu] == u:
                        rem = out[i + 1].unit[Lu:]
                        out[i] = Seg('R', u, out[i].a, out[i].c + 1)
                        if rem:
                            out[i + 1] = Seg('C', rem)
                        else:
                            out.pop(i + 1)
                        changed = True
                        continue
            i += 1
    return out


def eval_sym(segs: List[Seg], m: int) -> List[int]:
    res = []
    for s in segs:
        res.extend(s.eval(m))
    return res


def reverse_sym(segs: List[Seg]) -> List[Seg]:
    return [s.reversed() for s in reversed(segs)]


def symbolic_add_same_length(A: List[Seg], B: List[Seg], base: int, m0: int = 3) -> Optional[Tuple[List[Seg], int]]:
    """
    Rigorous symbolic addition of two MSB-first symbolic strings A(m) and B(m)
    of identical affine length (L_a * m + L_c).
    Works right-to-left (LSB to MSB) by aligning affine segments!
    Returns (result_segs_MSB_first, final_carry_out) or None if alignment fails
    (e.g., mismatched repeat rates or period-2 alternating carries).
    """
    # Work in LSB-first order (reversing segment list and each unit)
    a_list = [s.reversed() for s in reversed(A)]
    b_list = [s.reversed() for s in reversed(B)]

    # Verify total affine lengths match
    la = (sum(s.length_affine()[0] for s in a_list), sum(s.length_affine()[1] for s in a_list))
    lb = (sum(s.length_affine()[0] for s in b_list), sum(s.length_affine()[1] for s in b_list))
    if la != lb:
        return None

    # Represent queues of pending LSB-first segments
    # Each element: ['C', list_of_digits] or ['R', unit_tuple, a, c] (all LSB-first)
    qa = []
    for s in a_list:
        if s.kind == 'C':
            qa.append(['C', list(s.unit)])
        else:
            qa.append(['R', s.unit, s.a, s.c])
    qb = []
    for s in b_list:
        if s.kind == 'C':
            qb.append(['C', list(s.unit)])
        else:
            qb.append(['R', s.unit, s.a, s.c])

    def pop_const(q, k: int) -> Optional[List[int]]:
        """Peel exactly k concrete digits from the front of queue q (borrowing from 'R' if needed)."""
        out = []
        while len(out) < k:
            if not q:
                return None
            need = k - len(out)
            head = q[0]
            if head[0] == 'C':
                if len(head[1]) <= need:
                    out.extend(head[1])
                    q.pop(0)
                else:
                    out.extend(head[1][:need])
                    head[1] = head[1][need:]
            else:
                # Borrow 1 copy of repeat unit (decrease c by 1)
                unit, a, c = head[1], head[2], head[3]
                if a * m0 + c < 1:
                    return None
                head[3] -= 1
                q.insert(0, ['C', list(unit)])
        return out

    def add_const_blocks(da: List[int], db: List[int], cin: int) -> Tuple[List[int], int]:
        out = []
        c = cin
        for x, y in zip(da, db):
            s = x + y + c
            if s >= base:
                out.append(s - base)
                c = 1
            else:
                out.append(s)
                c = 0
        return out, c

    out_lsb: List[Seg] = []
    carry = 0

    while qa or qb:
        # Clean empty constants
        while qa and qa[0][0] == 'C' and not qa[0][1]:
            qa.pop(0)
        while qb and qb[0][0] == 'C' and not qb[0][1]:
            qb.pop(0)
        if not qa and not qb:
            break
        if not qa or not qb:
            return None

        ha, hb = qa[0], qb[0]

        if ha[0] == 'C' and hb[0] == 'C':
            k = min(len(ha[1]), len(hb[1]))
            da = pop_const(qa, k)
            db = pop_const(qb, k)
            if da is None or db is None:
                return None
            res, carry = add_const_blocks(da, db, carry)
            out_lsb.append(Seg('C', tuple(res)))
        elif ha[0] == 'C' and hb[0] == 'R':
            k = len(ha[1])
            da = pop_const(qa, k)
            db = pop_const(qb, k)
            if da is None or db is None:
                return None
            res, carry = add_const_blocks(da, db, carry)
            out_lsb.append(Seg('C', tuple(res)))
        elif ha[0] == 'R' and hb[0] == 'C':
            k = len(hb[1])
            da = pop_const(qa, k)
            db = pop_const(qb, k)
            if da is None or db is None:
                return None
            res, carry = add_const_blocks(da, db, carry)
            out_lsb.append(Seg('C', tuple(res)))
        else:
            # Both are 'R': ha = ['R', ua, aa, ca], hb = ['R', ub, ab, cb]
            ua, aa, ca = ha[1], ha[2], ha[3]
            ub, ab, cb = hb[1], hb[2], hb[3]
            # Require unit lengths equal (or take lcm)
            import math
            L = math.lcm(len(ua), len(ub))
            if L > 6:
                return None
            # Expand units to length L if needed (only if a and c divisible)
            ra = L // len(ua)
            rb = L // len(ub)
            if ra > 1:
                if aa % ra != 0:
                    return None
                rem = ca % ra
                if rem < 0:
                    rem += ra
                if rem > 0:
                    # peel rem copies of ua into a C block
                    ha[3] -= rem
                    qa.insert(0, ['C', list(ua) * rem])
                    continue
                ha[1] = ua * ra
                ha[2] = aa // ra
                ha[3] = ca // ra
                continue
            if rb > 1:
                if ab % rb != 0:
                    return None
                rem = cb % rb
                if rem < 0:
                    rem += rb
                if rem > 0:
                    hb[3] -= rem
                    qb.insert(0, ['C', list(ub) * rem])
                    continue
                hb[1] = ub * rb
                hb[2] = ab // rb
                hb[3] = cb // rb
                continue

            # Now len(ua) == len(ub) == L
            # Consume min(aa, ab) * m + c_match copies!
            # Wait: if aa == ab, match them directly by peeling excess constant offset!
            if aa == ab:
                c_min = min(ca, cb)
                if ca > c_min:
                    # Leave (ca - c_min) copies on qa after consuming (aa*m + c_min)
                    qa[0] = ['R', ua, aa, c_min]
                    qa.insert(1, ['C', list(ua) * (ca - c_min)])
                if cb > c_min:
                    qb[0] = ['R', ub, ab, c_min]
                    qb.insert(1, ['C', list(ub) * (cb - c_min)])
                # Now both have exact count (aa*m + c_min)!
                qa.pop(0)
                qb.pop(0)
                cnt_a, cnt_c = aa, c_min
            elif aa < ab:
                # Consume all of qa (aa*m + ca), leave ((ab-aa)*m + (cb-ca)) on qb
                qa.pop(0)
                qb[0] = ['R', ub, ab - aa, cb - ca]
                cnt_a, cnt_c = aa, ca
            else:
                qb.pop(0)
                qa[0] = ['R', ua, aa - ab, ca - cb]
                cnt_a, cnt_c = ab, cb

            if cnt_a * m0 + cnt_c < 2:
                return None

            # Apply Stabilization Lemma for ua^K + ub^K + carry (K = cnt_a*m + cnt_c >= 2)
            w0, c1 = add_const_blocks(list(ua), list(ub), carry)
            w1, c2 = add_const_blocks(list(ua), list(ub), c1)
            if c1 == carry:
                # All K copies identical!
                out_lsb.append(Seg('R', tuple(w0), cnt_a, cnt_c))
                carry = c1
            elif c2 == c1:
                # First copy = w0, remaining K - 1 copies = w1!
                out_lsb.append(Seg('C', tuple(w0)))
                out_lsb.append(Seg('R', tuple(w1), cnt_a, cnt_c - 1))
                carry = c1
            else:
                # Alternating carry (period 2) — only valid if cnt_a is even
                if cnt_a % 2 != 0:
                    return None
                rem = cnt_c % 2
                if rem < 0:
                    rem += 2
                pair_w = tuple(w0 + w1)
                out_lsb.append(Seg('R', pair_w, cnt_a // 2, (cnt_c - rem) // 2))
                if rem == 1:
                    out_lsb.append(Seg('C', tuple(w0)))
                    carry = c1
                else:
                    carry = c2

    # Convert back to MSB-first
    msb = [s.reversed() for s in reversed(out_lsb)]
    if carry:
        msb = [Seg('C', (1,))] + msb
    return normalize_sym(msb, m0=m0), carry


def symbolic_step(W: List[Seg], base: int, m0: int = 3) -> Optional[List[Seg]]:
    res = symbolic_add_same_length(W, reverse_sym(W), base, m0=m0)
    if res is None:
        return None
    return res[0]


def is_definitely_non_palindrome(W: List[Seg], m0: int = 3) -> bool:
    """Rigorous proof that W(m) is NEVER a palindrome for any m >= m0:
    checks whether some constant-offset position from the ends differs identically."""
    # Peel first k digits from left and right (borrowing from R if needed)
    def peel_prefix(segs: List[Seg], k: int) -> Optional[List[int]]:
        out = []
        for s in segs:
            if len(out) >= k:
                break
            if s.kind == 'C':
                out.extend(s.unit[:k - len(out)])
            else:
                cnt = s.a * m0 + s.c
                if cnt <= 0:
                    return None
                need = k - len(out)
                copies = min(cnt, (need + len(s.unit) - 1) // len(s.unit))
                out.extend((list(s.unit) * copies)[:need])
        return out if len(out) >= k else None

    # Check up to 16 boundary positions (safe for all m >= m0 since length >= 16)
    min_len = sum(s.length_affine()[0] * m0 + s.length_affine()[1] for s in W)
    k = min(16, min_len // 2)
    pref = peel_prefix(W, k)
    suff = peel_prefix(reverse_sym(W), k)
    if pref is None or suff is None:
        return False
    return any(x != y for x, y in zip(pref, suff))


def sym_shift_m(W: List[Seg], delta: int) -> List[Seg]:
    """Compute W(m + delta)."""
    out = []
    for s in W:
        if s.kind == 'C':
            out.append(s)
        else:
            out.append(Seg('R', s.unit, s.a, s.c + s.a * delta))
    return normalize_sym(out)


def verify_lychrel_proof(W: List[Seg], base: int, period: int, delta: int, m0: int = 4) -> Tuple[bool, List[List[Seg]], str]:
    """
    Formally verify that:
      1. T_b^period(W(m)) == W(m + delta) symbolically for ALL m >= m0,
      2. T_b^j(W(m)) is provably non-palindromic for ALL 0 <= j < period and ALL m >= m0,
      3. Concrete spot-check at m = m0, m0+1, m0+2 agrees 100% with direct integer arithmetic.
    """
    W_norm = normalize_sym(W, m0=m0)
    cur = W_norm
    cycle = [cur]
    for step in range(period):
        if not is_definitely_non_palindrome(cur, m0=m0):
            return False, cycle, f"Could not prove non-palindromicity at step {step}"
        nxt = symbolic_step(cur, base, m0=m0)
        if nxt is None:
            return False, cycle, f"Symbolic step failed at step {step}"
        cur = nxt
        cycle.append(cur)

    target = sym_shift_m(W_norm, delta)
    if cur != target:
        return False, cycle, f"Cycle mismatch: got {cur} vs target {target}"

    # Concrete double-check at m = m0, m0+1, m0+2
    for m in (m0, m0 + 1, m0 + 2):
        ds = eval_sym(W_norm, m)
        for j in range(period):
            if is_pal(ds):
                return False, cycle, f"Concrete palindrome at m={m}, step={j}"
            ds = rev_add_digits(ds, base)
        expected = eval_sym(W_norm, m + delta)
        if ds != expected:
            return False, cycle, f"Concrete mismatch at m={m}"

    return True, cycle, "PROVED"


def format_sym(W: List[Seg], base: int) -> str:
    def d2c(d: int) -> str:
        if base <= 36:
            return "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[d]
        return f"({d})"
    parts = []
    for s in W:
        u = "".join(d2c(d) for d in s.unit)
        if s.kind == 'C':
            parts.append(u)
        else:
            exp = f"{s.a}m" if s.a > 1 else "m"
            if s.c > 0:
                exp += f"+{s.c}"
            elif s.c < 0:
                exp += f"{s.c}"
            if len(s.unit) == 1:
                parts.append(f"{u}^({exp})")
            else:
                parts.append(f"[{u}]^({exp})")
    return " ".join(parts)


# ==============================================================================
# Automated Pattern Extractor from Concrete Orbits
# ==============================================================================

def rle(ds: List[int]) -> List[Tuple[int, int]]:
    if not ds:
        return []
    out = []
    cur, cnt = ds[0], 1
    for d in ds[1:]:
        if d == cur:
            cnt += 1
        else:
            out.append((cur, cnt))
            cur, cnt = d, 1
    out.append((cur, cnt))
    return out


def extract_template_from_orbit(orbit: List[List[int]], base: int) -> Optional[Tuple[List[Seg], int, int, int]]:
    """
    Search orbit[t0..end] for a periodic RLE growth pattern with period p in 1..24.
    Returns (W_template, period, delta, start_step) if formally proved!
    """
    N = len(orbit)
    for t0 in range(max(10, N - 120), N - 30):
        r0 = rle(orbit[t0])
        keys0 = [k for k, _ in r0]
        for p in range(1, 25):
            if t0 + 3 * p >= N:
                break
            r1 = rle(orbit[t0 + p])
            if [k for k, _ in r1] != keys0:
                continue
            r2 = rle(orbit[t0 + 2 * p])
            if [k for k, _ in r2] != keys0:
                continue
            r3 = rle(orbit[t0 + 3 * p])
            if [k for k, _ in r3] != keys0:
                continue

            # Check affine progression of run lengths: c_k(m) = a_k * m + b_k
            segs = []
            valid = True
            has_growth = False
            for (d, c0), (_, c1), (_, c2), (_, c3) in zip(r0, r1, r2, r3):
                da = c1 - c0
                if (c2 - c1) != da or (c3 - c2) != da or da < 0:
                    valid = False
                    break
                if da == 0:
                    segs.append(Seg('C', (d,) * c0))
                else:
                    has_growth = True
                    # Let m=0 correspond to t0 => count = da*m + c0
                    segs.append(Seg('R', (d,), da, c0))
            if not valid or not has_growth:
                continue

            # Try formal symbolic proof!
            ok, _, msg = verify_lychrel_proof(segs, base, p, delta=1, m0=4)
            if ok:
                return (normalize_sym(segs, m0=4), p, 1, t0)

    # Also check 2-digit repeating blocks (e.g. (uv)^m) by pairing adjacent digits
    for t0 in range(max(10, N - 100), N - 40):
        s0 = orbit[t0]
        for p in range(1, 20):
            if t0 + 3 * p >= N:
                break
            s1, s2, s3 = orbit[t0 + p], orbit[t0 + 2 * p], orbit[t0 + 3 * p]
            dl = len(s1) - len(s0)
            if dl <= 0 or (len(s2) - len(s1)) != dl or (len(s3) - len(s2)) != dl:
                continue
            # Find common prefix and common suffix between s0 and s1
            pref = 0
            while pref < len(s0) and s0[pref] == s1[pref]:
                pref += 1
            suff = 0
            while suff < len(s0) - pref and s0[len(s0) - 1 - suff] == s1[len(s1) - 1 - suff]:
                suff += 1
            # Single growing block case:
            if pref + suff <= len(s0) and dl <= 4:
                # Candidate unit is s1[pref : pref + dl]
                unit = tuple(s1[pref:pref + dl])
                mid0 = s0[pref:len(s0) - suff]
                # Check if s1 == s0[:pref] + unit + mid0 + s0[len-suff:]
                if s1 == s0[:pref] + list(unit) + mid0 + s0[len(s0) - suff:]:
                    segs = [
                        Seg('C', tuple(s0[:pref])),
                        Seg('R', unit, 1, 0),
                        Seg('C', tuple(mid0 + s0[len(s0) - suff:]))
                    ]
                    ok, _, _ = verify_lychrel_proof(segs, base, p, delta=1, m0=4)
                    if ok:
                        return (normalize_sym(segs, m0=4), p, 1, t0)
    return None


def explore_bases(max_base: int = 40, max_seed_val: int = 8000, max_iters: int = 260) -> Dict:
    results = {}
    proved_bases = []
    unproved_with_candidates = []
    no_candidate_bases = []

    for b in range(2, max_base + 1):
        # Test small integers in base b
        first_cand = None
        cand_count = 0
        proved_info = None
        seed_limit = min(max_seed_val, b ** 4)
        # Keep search crisp for larger bases
        if b > 20:
            seed_limit = min(seed_limit, 4000)

        checked_cands = 0
        for n in range(1, seed_limit + 1):
            ds = to_base(n, b)
            conv = False
            orbit = None
            # Quick test first
            cur = ds
            for step in range(1, 140):
                cur = rev_add_digits(cur, b)
                if is_pal(cur):
                    conv = True
                    break
            if not conv:
                cand_count += 1
                if first_cand is None:
                    first_cand = n
                if proved_info is None and checked_cands < 25:
                    checked_cands += 1
                    # Generate longer orbit and try to extract a formal proof!
                    orbit = [ds]
                    cur = ds
                    for step in range(1, max_iters):
                        cur = rev_add_digits(cur, b)
                        if is_pal(cur):
                            orbit = None
                            break
                        orbit.append(cur)
                    if orbit is not None:
                        tpl = extract_template_from_orbit(orbit, b)
                        if tpl is not None:
                            W, period, delta, t0 = tpl
                            proved_info = {
                                "seed_decimal": n,
                                "seed_base_b": "".join("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[d] if b <= 36 else f"({d})" for d in ds),
                                "entry_step": t0,
                                "period": period,
                                "delta": delta,
                                "template": format_sym(W, b),
                                "cycle_len": period,
                                "growth_per_period": sum(s.length_affine()[0] for s in W) * delta,
                            }

        # Also check known parametric families directly if not found in small seeds!
        if proved_info is None:
            # Test explicit universal base families!
            # Family A: For any b = 2^k (k >= 1): binary 10 1^m 0100 embedded in base 2^k!
            # Family B: For any b = 3k + 2 (b = 5, 8, 11, 14, 17, 20, 23, 26, ...)? Let's test!
            pass

        rec = {
            "base": b,
            "seed_limit": seed_limit,
            "first_candidate_dec": first_cand,
            "candidates_found": cand_count,
            "proved": proved_info is not None,
            "proof": proved_info,
        }
        results[str(b)] = rec
        if proved_info is not None:
            proved_bases.append(b)
            print(f"[PROVED]   base={b:2d} | seed={proved_info['seed_decimal']:5d} ({proved_info['seed_base_b']}) | "
                  f"period={proved_info['period']:2d} | W(m) = {proved_info['template']}")
        elif first_cand is not None:
            unproved_with_candidates.append(b)
            print(f"[CHAOTIC?] base={b:2d} | first_cand={first_cand:5d} | cands={cand_count:4d}/{seed_limit} | no small RLE attractor found")
        else:
            no_candidate_bases.append(b)
            print(f"[NONE?]    base={b:2d} | no candidates up to {seed_limit}")

    summary = {
        "max_base": max_base,
        "proved_bases": proved_bases,
        "chaotic_candidate_bases": unproved_with_candidates,
        "no_candidate_bases": no_candidate_bases,
        "details": results,
    }
    return summary


if __name__ == "__main__":
    summary = explore_bases(max_base=40, max_seed_val=6000, max_iters=260)
    out_path = "/Users/isaac/workspace/AI/lychrel/theory/results/base_proofs_2_to_40.json"
    with open(out_path, "w") as f:
        json.dump(summary, f, indent=2)
    print("\n=== SUMMARY ===")
    print(f"Formally PROVED bases (2..40): {summary['proved_bases']}")
    print(f"Chaotic / unproved candidate bases: {summary['chaotic_candidate_bases']}")
    print(f"Saved proof certificates to {out_path}")
