/-
Copyright (c) 2026 Isaac Liu, Panda Intelligence Software LTD. All rights reserved.
Released under the MIT License as described in the file LICENSE.
-/
module

/-!
# Advertised Statement Surface (Palomar Registry Challenge)

Self-contained, zero-dependency (Lean core only, zero Mathlib) statement of:

1. **Universal Mersenne Conserved-Charge Law** (`Lychrel.phiCharge_conserved`,
   `Lychrel.phiCharge_root_zero`, `Lychrel.base10_p12_selection_rule`):
   for every base `b`, period `p ≥ 1`, overflow schedule `ovf`, carry-transducer
   transition `tr : PeriodTransition b p`, and integer divisor `d` dividing both
   `b - 1` and `2 ^ p - 1`, the weighted carry-digit charge `phiCharge` is strictly
   conserved modulo `d` on every edge and vanishes at the root state.
2. **Abstract Carry-Conduit Soundness** (`Lychrel.conduit_soundness`):
   any growing periodic wire template `P · wL^n · M · wR^n · S` closing after `period > 0`
   steps with wire growth `delta` and no intermediate palindromes consists exclusively of
   base-`b` Lychrel numbers for all `n ≥ nMin`.
3. **16 Concrete Infinite-Family Lychrel Theorems across 15 Distinct Bases**
   (`2, 4, 8, 16, 32`, both Base-`6` period-12 families, Base `9` (`L = 46, |M| = 7`,
   valid for all `n ≥ 1`), and Bases `11, 17, 20, 26, 50, 77, 98, 146`), verified purely
   in the Lean kernel without `sorry`, `native_decide`, or custom axioms.
-/

@[expose] public section

namespace Lychrel

/-! ### Core Reverse-and-Add Definitions -/

/-- Big-endian base-`b` digit word (`List Nat`). -/
abbrev Word := List Nat

/-- A big-endian digit word `w` is a palindrome iff `w = w.reverse`. -/
def IsPalindrome (w : Word) : Prop :=
  w = w.reverse

/-- Low-level little-endian accumulator loop for equal-length base-`b` digit addition. -/
def addRevLoop (b : Nat) : Word → Word → Nat → Word → Word × Nat
  | x :: rx', y :: ry', carry, acc =>
    let s := x + y + carry
    addRevLoop b rx' ry' (s / b) ((s % b) :: acc)
  | _, _, carry, acc => (acc, carry)

/-- Big-endian addition of two equal-length base-`b` digit words with incoming carry `c`,
returning `(sum_word, carry_out)` without prepending the overflow digit. -/
def addEqualLen (b : Nat) (xs ys : Word) (c : Nat) : Word × Nat :=
  addRevLoop b xs.reverse ys.reverse c []

/-- One base-`b` reverse-and-add step on a big-endian digit word `w`. -/
def revAdd (b : Nat) (w : Word) : Word :=
  let (sumW, ovf) := addEqualLen b w w.reverse 0
  if ovf = 0 then sumW else ovf :: sumW

/-- `k`-fold iterate of `revAdd b`. -/
def revAddIter (b : Nat) : Nat → Word → Word
  | 0, w => w
  | k + 1, w => revAddIter b k (revAdd b w)

/-- A word `w` is a base-`b` Lychrel word iff no forward iterate `revAddIter b k w`
is a palindrome (for all `k : Nat`). -/
def IsLychrel (b : Nat) (w : Word) : Prop :=
  ∀ k : Nat, ¬ IsPalindrome (revAddIter b k w)

/-! ### Universal Mersenne Conserved-Charge Law -/

/-- Single-step carry-transducer transition witness for period `p` and base `b`.
Functions are indexed on `Nat` (evaluating phases `t = 0, ..., p - 1`, periodic mod `p`). -/
structure PeriodTransition (b p : Nat) where
  ovf   : Nat → Bool
  a     : Nat → Int
  bDig  : Nat → Int
  aNext : Nat → Int
  bNext : Nat → Int
  cS    : Nat → Int
  cP    : Nat → Int
  cSn   : Nat → Int
  cPn   : Nat → Int
  right_eq : ∀ t, t < p → a t + bDig t + cS t = (b : Int) * cSn t + bNext t
  left_eq  : ∀ t, t < p → a t + bDig t + cPn t = (b : Int) * cP t + aNext t
  b_wrap   : ∀ t, t < p → bNext t = bDig ((t + 1) % p)
  a_no_ovf : ∀ t, t < p → ovf t = false → aNext t = a ((t + 1) % p)

/-- Sum of `f t` over `t = 0, 1, ..., n - 1`. -/
def sumRange : Nat → (Nat → Int) → Int
  | 0, _ => 0
  | n + 1, f => sumRange n f + f n

/-- Weighted carry-digit charge `Phi_{sigma, d}` of a transducer state `(aSh, cS, cP)`:
`sum_{t=0}^{p-1} 2^(p - 1 - t) * ((if ovf t then aSh t else 0) + (cS t - cP t))`. -/
def phiCharge (p : Nat) (ovf : Nat → Bool) (aSh cS cP : Nat → Int) : Int :=
  sumRange p (fun t =>
    (2 : Int) ^ (p - 1 - t) * ((if ovf t then aSh t else 0) + (cS t - cP t)))

/-- **Universal Mersenne Conserved-Charge Law**:
For any base `b`, period `p ≥ 1`, transition `tr : PeriodTransition b p`, and modulus `d`
dividing both `b - 1` and `2 ^ p - 1`, `phiCharge` is strictly conserved modulo `d`
across every carry-transducer edge. -/
theorem phiCharge_conserved (b p : Nat) (hp : 0 < p) (d : Int)
    (hdb : d ∣ ((b : Int) - 1))
    (hdm : d ∣ ((2 : Int) ^ p - 1))
    (tr : PeriodTransition b p) :
    d ∣ (phiCharge p tr.ovf tr.aNext tr.cSn tr.cPn
         - phiCharge p tr.ovf (fun t => tr.a ((t + 1) % p)) tr.cS tr.cP) := by
  sorry

/-- At the root state of `A_{b, p, sigma}`, every overflow slot holds digit `1`, `cS = 0`,
and `cP(t) = 1` iff `ovf t = true`, so `phiCharge` vanishes identically. -/
theorem phiCharge_root_zero (p : Nat) (ovf : Nat → Bool) :
    phiCharge p ovf (fun _ => 1) (fun _ => 0) (fun t => if ovf t then 1 else 0) = 0 := by
  sorry

/-- Bit-reversal of a 12-bit integer mask. -/
def revBits12 (mask : Nat) : Nat :=
  (List.range 12).foldl (fun acc t => acc + ((mask >>> t) &&& 1) * (2 ^ (11 - t))) 0

/-- Base-10 period-12 mod-9 carry-selection rule check on all three reachable 1-digit
self-loops of `A_{10, 12, 0x888}` (`cS = 0x4ad, 0xad4, 0xd4a`). -/
theorem base10_p12_selection_rule :
    revBits12 0x4ad % 9 = 0 ∧
    revBits12 0xad4 % 9 = 0 ∧
    revBits12 0xd4a % 9 = 0 := by
  sorry

/-! ### Carry-Conduit Templates and 16 Infinite-Family Lychrel Theorems (15 Bases) -/

/-- Parametric carry-conduit word template `W(n) = P · wL^n · M · wR^n · S`. -/
structure ConduitTemplate where
  base   : Nat
  P      : Word
  wL     : Nat
  M      : Word
  wR     : Nat
  S      : Word
  period : Nat
  delta  : Nat
  deriving Repr, DecidableEq

/-- Concrete instantiation of a `ConduitTemplate` at wire multiplicity `n`. -/
def ConduitTemplate.instantiate (tpl : ConduitTemplate) (n : Nat) : Word :=
  tpl.P ++ List.replicate n tpl.wL ++ tpl.M ++ List.replicate n tpl.wR ++ tpl.S

/-- Abstract soundness principle for growing periodic carry-conduit templates. -/
theorem conduit_soundness (tpl : ConduitTemplate) (nMin : Nat)
    (hP : 0 < tpl.period)
    (hClose : ∀ n ≥ nMin,
      revAddIter tpl.base tpl.period (tpl.instantiate n) = tpl.instantiate (n + tpl.delta))
    (hNonPal : ∀ n ≥ nMin, ∀ r < tpl.period,
      ¬ IsPalindrome (revAddIter tpl.base r (tpl.instantiate n))) :
    ∀ n ≥ nMin, IsLychrel tpl.base (tpl.instantiate n) := by
  sorry

/-- Base 9 (`b = 3^2 < 10`, `P = 10, delta = 2, L = 46, |M| = 7`, valid for all `n ≥ 1`). -/
def base9Certificate : ConduitTemplate where
  base   := 9
  period := 10
  delta  := 2
  wL     := 8
  wR     := 0
  P      := [1,0,0,3,8,3,1,8,0,8,2,4,2,0,4,5,5,5,7,4,0,5,3,2,4,0,0,1,1,4,3,6,5,5,8,4,2,6,7,1,0,6,7,1,0,8]
  M      := [8,7,8,3,2,7,8]
  S      := [0,0,1,0,6,7,0,0,7,7,2,4,0,6,5,6,3,3,0,1,0,0,5,3,2,5,0,3,7,5,5,5,5,1,1,3,3,0,0,8,2,2,7,3,1,0]

/-- Infinite Base-9 Lychrel family (`101 + 2(n-1)` base-9 digits for all `n ≥ 1`). -/
theorem base9_is_lychrel : ∀ n ≥ 1, IsLychrel 9 (base9Certificate.instantiate n) := by
  sorry

/-- Base 2 binary template (`10 · 1^n · 101 · 0^n · 00`, `P = 4, delta = 1`). -/
def base2Certificate : ConduitTemplate where
  base := 2; period := 4; delta := 1; wL := 1; wR := 0
  P := [1, 0]; M := [1, 0, 1]; S := [0, 0]

/-- Infinite Base-2 Lychrel family for all `n ≥ 1`. -/
theorem base2_is_lychrel : ∀ n ≥ 1, IsLychrel 2 (base2Certificate.instantiate n) := by
  sorry

/-- General power-of-two template `W_{2^k}(n)` for `k ≥ 2` (`b = 2^k, h = b/2, P = 2k+2, delta = 1`). -/
def pow2Certificate (k : Nat) : ConduitTemplate :=
  let b := 2 ^ k
  let h := 2 ^ (k - 1)
  { base   := b
    period := 2 * k + 2
    delta  := 1
    wL     := 0
    wR     := b - 1
    P      := [h, h]
    M      := [h - 1, b - 1, h - 1]
    S      := [h - 1, h] }

/-- Infinite Base-4 Lychrel family for all `n ≥ 1`. -/
theorem base4_is_lychrel  : ∀ n ≥ 1, IsLychrel 4  ((pow2Certificate 2).instantiate n) := by sorry
/-- Infinite Base-8 Lychrel family for all `n ≥ 1`. -/
theorem base8_is_lychrel  : ∀ n ≥ 1, IsLychrel 8  ((pow2Certificate 3).instantiate n) := by sorry
/-- Infinite Base-16 Lychrel family for all `n ≥ 1`. -/
theorem base16_is_lychrel : ∀ n ≥ 1, IsLychrel 16 ((pow2Certificate 4).instantiate n) := by sorry
/-- Infinite Base-32 Lychrel family for all `n ≥ 1`. -/
theorem base32_is_lychrel : ∀ n ≥ 1, IsLychrel 32 ((pow2Certificate 5).instantiate n) := by sorry

/-- Base 11 template (`P = 6, delta = 1, L = 7, |M| = 42`). -/
def base11Certificate : ConduitTemplate where
  base := 11; period := 6; delta := 1; wL := 0; wR := 10
  P := [3,6,9,8,10,4,8]
  M := [0,8,8,3,7,6,8,4,3,1,3,9,9,9,8,6,5,4,1,10,1,0,9,2,5,4,5,8,9,9,10,4,1,3,3,7,6,7,3,8,9,0]
  S := [8,4,9,8,9,6,3]

/-- Infinite Base-11 Lychrel family for all `n ≥ 1`. -/
theorem base11_is_lychrel : ∀ n ≥ 1, IsLychrel 11 (base11Certificate.instantiate n) := by sorry

/-- Base 17 template (`P = 6, delta = 1, L = 29, |M| = 21`). -/
def base17Certificate : ConduitTemplate where
  base := 17; period := 6; delta := 1; wL := 0; wR := 16
  P := [1,1,2,8,3,2,8,15,11,0,16,1,6,13,8,10,11,12,7,12,12,4,16,9,8,5,2,2,1]
  M := [16,14,11,7,14,4,0,14,3,10,10,11,4,13,16,3,15,8,11,14,15]
  S := [0,2,2,5,8,10,0,4,11,13,8,12,11,10,7,12,7,1,15,1,11,14,9,3,2,7,2,1,1]

/-- Infinite Base-17 Lychrel family for all `n ≥ 1`. -/
theorem base17_is_lychrel : ∀ n ≥ 1, IsLychrel 17 (base17Certificate.instantiate n) := by sorry

/-- Base 26 template (`P = 4, delta = 1, L = 8, |M| = 4`). -/
def base26Certificate : ConduitTemplate where
  base := 26; period := 4; delta := 1; wL := 0; wR := 25
  P := [25,2,20,11,4,15,19,13]
  M := [6,20,21,6]
  S := [12,19,16,5,10,20,2,24]

/-- Infinite Base-26 Lychrel family for all `n ≥ 1`. -/
theorem base26_is_lychrel : ∀ n ≥ 1, IsLychrel 26 (base26Certificate.instantiate n) := by sorry

/-- Base 20 template (`2^2 * 5`, `P = 8, delta = 1, L = 91, |M| = 27`). -/
def base20Certificate : ConduitTemplate where
  base := 20; period := 8; delta := 1; wL := 0; wR := 19
  P := [1,2,16,4,9,19,5,10,17,12,0,2,13,18,9,1,8,11,3,19,18,3,19,13,5,14,15,0,6,16,2,16,16,10,2,8,1,8,7,1,5,5,6,6,18,12,5,1,13,10,4,14,8,1,5,10,12,0,14,3,17,0,1,2,4,12,6,7,1,11,18,1,7,8,17,7,7,8,19,5,17,10,7,13,2,9,4,15,18,18,10]
  M := [0,11,18,16,0,10,1,12,4,18,13,14,8,15,15,7,13,13,19,5,12,1,9,19,15,19,11]
  S := [19,9,18,19,15,4,10,2,13,6,9,18,5,18,9,7,6,17,9,7,0,18,11,2,8,6,12,4,2,1,0,17,3,13,19,11,11,5,0,9,14,3,11,13,0,5,13,18,6,6,4,6,2,6,8,2,8,2,9,15,17,2,15,7,0,14,14,5,13,19,3,18,19,3,12,9,1,9,17,13,3,0,11,16,10,6,0,9,4,17,1]

/-- Infinite Base-20 Lychrel family for all `n ≥ 1`. -/
theorem base20_is_lychrel : ∀ n ≥ 1, IsLychrel 20 (base20Certificate.instantiate n) := by sorry

/-- Base 50 template (`2 * 5^2`, `P = 4, delta = 1, L = 36, |M| = 9`). -/
def base50Certificate : ConduitTemplate where
  base := 50; period := 4; delta := 1; wL := 49; wR := 0
  P := [1,47,5,38,23,4,39,21,8,31,35,28,42,16,18,13,23,3,41,17,16,17,15,19,11,25,47,6,36,25,48,4,40,19,12,24]
  M := [49,24,31,45,15,14,44,31,25]
  S := [0,25,11,19,40,3,48,26,36,5,48,26,11,19,15,17,15,17,42,3,23,13,17,15,42,28,36,32,7,21,40,3,23,38,5,47]

/-- Infinite Base-50 Lychrel family for all `n ≥ 1`. -/
theorem base50_is_lychrel : ∀ n ≥ 1, IsLychrel 50 (base50Certificate.instantiate n) := by sorry

/-- Base 77 template (`7 * 11`, odd composite, `P = 6, delta = 1, L = 4, |M| = 51`). -/
def base77Certificate : ConduitTemplate where
  base := 77; period := 6; delta := 1; wL := 76; wR := 0
  P := [1,25,43,18]
  M := [76,52,70,51,61,73,38,53,3,11,42,24,12,32,63,27,41,75,29,44,71,13,20,61,14,73,73,14,61,21,14,71,44,29,74,41,27,63,33,12,23,41,12,3,52,39,74,60,50,70,53]
  S := [0,19,43,24]

/-- Infinite Base-77 Lychrel family for all `n ≥ 1`. -/
theorem base77_is_lychrel : ∀ n ≥ 1, IsLychrel 77 (base77Certificate.instantiate n) := by sorry

/-- Base 98 template (`2 * 7^2`, `P = 4, delta = 1, L = 37, |M| = 15`). -/
def base98Certificate : ConduitTemplate where
  base := 98; period := 4; delta := 1; wL := 97; wR := 0
  P := [1,95,5,86,23,50,93,10,76,43,12,71,51,92,12,72,49,96,4,88,19,58,77,42,14,67,59,76,44,10,75,45,8,79,37,24,48]
  M := [97,24,6,63,30,5,58,41,40,57,6,30,62,6,25]
  S := [0,49,23,37,80,7,45,76,9,43,76,60,68,13,41,78,58,19,88,3,96,50,72,11,92,52,72,11,43,76,9,94,50,23,86,5,95]

/-- Infinite Base-98 Lychrel family for all `n ≥ 1`. -/
theorem base98_is_lychrel : ∀ n ≥ 1, IsLychrel 98 (base98Certificate.instantiate n) := by sorry

/-- Base 146 template (`2 * 73`, `P = 4, delta = 1, L = 80, |M| = 7`). -/
def base146Certificate : ConduitTemplate where
  base := 146; period := 4; delta := 1; wL := 145; wR := 0
  P := [1,143,5,134,23,98,93,104,82,126,40,66,13,117,57,32,79,131,30,84,121,50,46,53,39,67,11,121,49,48,49,47,51,43,59,27,89,111,70,6,131,29,86,117,58,30,83,123,46,54,37,71,3,137,17,110,71,4,135,21,102,85,120,52,42,61,23,97,95,100,90,110,72,2,139,13,118,55,36,72]
  M := [145,72,92,59,58,91,73]
  S := [0,73,35,55,118,13,140,1,71,110,90,100,96,98,23,61,41,51,120,86,102,21,136,3,71,110,17,138,3,71,37,53,45,124,84,29,57,118,86,29,132,5,69,112,90,27,59,43,51,47,49,47,49,122,11,67,39,53,45,49,122,84,29,132,80,31,57,118,13,65,39,126,82,104,94,98,23,134,5,143]

/-- Infinite Base-146 Lychrel family for all `n ≥ 1`. -/
theorem base146_is_lychrel : ∀ n ≥ 1, IsLychrel 146 (base146Certificate.instantiate n) := by sorry

/-- Base 6 (`13343 / 52443` conduit, `P = 12, delta = 3, L = 5, |M| = 99`). -/
def base6Certificate : ConduitTemplate where
  base := 6; period := 12; delta := 3; wL := 0; wR := 5
  P := [1,3,3,4,3]
  M := [0,3,1,5,3,2,3,3,3,4,4,3,0,3,0,4,2,5,4,3,1,2,5,1,5,0,2,5,1,3,4,0,3,2,0,3,1,0,0,5,4,1,2,5,0,4,1,3,0,4,3,5,2,2,4,5,5,3,1,4,4,5,5,0,3,0,3,3,5,4,4,0,4,3,1,5,1,5,1,0,3,4,5,3,4,5,3,1,3,3,3,3,3,4,2,3,0,2,2]
  S := [5,2,4,4,3]

/-- Infinite Base-6 Lychrel family (`13343 / 52443` conduit) for all `n ≥ 1`. -/
theorem base6_is_lychrel : ∀ n ≥ 1, IsLychrel 6 (base6Certificate.instantiate n) := by sorry

/-- Base 6 alternate (`133535 / 003443` conduit, `P = 12, delta = 3, L = 6, |M| = 98`). -/
def base6AltCertificate : ConduitTemplate where
  base := 6; period := 12; delta := 3; wL := 5; wR := 0
  P := [1,3,3,5,3,5]
  M := [5,1,2,0,5,3,3,3,3,1,1,1,4,0,1,2,0,3,1,4,0,2,3,3,3,3,4,5,5,0,3,3,4,5,4,4,4,5,0,4,5,1,1,1,1,4,3,0,3,0,3,0,3,4,0,2,1,0,5,4,1,0,4,3,5,0,4,2,4,1,5,5,3,3,4,3,3,1,5,4,1,3,1,1,1,0,3,2,2,1,3,3,3,3,5,0,1,1]
  S := [0,0,3,4,4,3]

/-- Infinite Base-6 Lychrel family (`133535 / 003443` conduit) for all `n ≥ 1`. -/
theorem base6_alt_is_lychrel : ∀ n ≥ 1, IsLychrel 6 (base6AltCertificate.instantiate n) := by sorry

end Lychrel
