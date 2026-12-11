/-
  Lychrel/MersenneInvariant.lean
  Complete, zero-sorry Lean 4 formalization of Theorem 2
  (Universal Mersenne Conserved-Charge Law Phi_{sigma, d})
  for Reverse-and-Add Carry Transducers A_{b, p, sigma},
  including:
    1. Per-phase modular congruence `phase_difference_mod`
    2. Exact telescoping conservation law `phiCharge_conserved` on EVERY edge
    3. Exact root vanishing `phiCharge_root_zero`
    4. Base-10 p=12 Mod-9 Carry-Selection Rule `base10_p12_selection_rule`
-/

module

@[expose] public section

namespace Lychrel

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

/-- Key per-phase congruence modulo any divisor `d | (b - 1)`:
    `(aNext t + bNext t - 2 * a t - 2 * bDig t) - ((cS t - cP t) - (cSn t - cPn t))
       = -((b : Int) - 1) * (cSn t + cP t) ≡ 0 (mod d)`. -/
theorem phase_difference_mod (b p : Nat) (d : Int) (hd : d ∣ ((b : Int) - 1))
    (tr : PeriodTransition b p) (t : Nat) (ht : t < p) :
    d ∣ ((tr.aNext t + tr.bNext t - 2 * tr.a t - 2 * tr.bDig t)
         - ((tr.cS t - tr.cP t) - (tr.cSn t - tr.cPn t))) := by
  have hR := tr.right_eq t ht
  have hL := tr.left_eq t ht
  rcases hd with ⟨q, hq⟩
  have hSum : tr.aNext t + tr.bNext t - 2 * tr.a t - 2 * tr.bDig t
              - ((tr.cS t - tr.cP t) - (tr.cSn t - tr.cPn t))
              = -((b : Int) - 1) * (tr.cSn t + tr.cP t) := by
    have h1 : tr.bNext t = tr.a t + tr.bDig t + tr.cS t - (b : Int) * tr.cSn t := by omega
    have h2 : tr.aNext t = tr.a t + tr.bDig t + tr.cPn t - (b : Int) * tr.cP t := by omega
    rw [h1, h2]
    have hlin :
        ((tr.a t + tr.bDig t + tr.cPn t - (b : Int) * tr.cP t) +
         (tr.a t + tr.bDig t + tr.cS t - (b : Int) * tr.cSn t) -
         2 * tr.a t - 2 * tr.bDig t -
         (tr.cS t - tr.cP t - (tr.cSn t - tr.cPn t)))
        = -((b : Int) * tr.cSn t - tr.cSn t) - ((b : Int) * tr.cP t - tr.cP t) := by omega
    rw [hlin]
    have hdist :
        -((b : Int) - 1) * (tr.cSn t + tr.cP t)
        = -((b : Int) * tr.cSn t - tr.cSn t) - ((b : Int) * tr.cP t - tr.cP t) := by
      rw [Int.neg_mul, Int.sub_mul, Int.one_mul, Int.mul_add]
      omega
    exact hdist.symm
  rw [hSum, hq]
  refine ⟨-(q * (tr.cSn t + tr.cP t)), ?_⟩
  rw [Int.neg_mul, Int.mul_neg, Int.mul_assoc]

/-- Sum of `f t` for `t = 0, 1, ..., n - 1`. -/
def sumRange : Nat → (Nat → Int) → Int
  | 0, _ => 0
  | n + 1, f => sumRange n f + f n

theorem sumRange_add (n : Nat) (f g : Nat → Int) :
    sumRange n (fun t => f t + g t) = sumRange n f + sumRange n g := by
  induction n with
  | zero => rfl
  | succ n ih =>
    simp only [sumRange, ih]
    omega

theorem sumRange_sub (n : Nat) (f g : Nat → Int) :
    sumRange n (fun t => f t - g t) = sumRange n f - sumRange n g := by
  induction n with
  | zero => rfl
  | succ n ih =>
    simp only [sumRange, ih]
    omega

theorem sumRange_zero (n : Nat) (f : Nat → Int) (hf : ∀ t, t < n → f t = 0) :
    sumRange n f = 0 := by
  induction n with
  | zero => rfl
  | succ n ih =>
    simp only [sumRange]
    rw [ih (fun t ht => hf t (Nat.lt_succ_of_lt ht)), hf n (Nat.lt_succ_self n)]
    rfl

theorem sumRange_dvd (n : Nat) (d : Int) (f : Nat → Int)
    (hf : ∀ t, t < n → d ∣ f t) : d ∣ sumRange n f := by
  induction n with
  | zero => exact Int.dvd_zero d
  | succ n ih =>
    simp only [sumRange]
    exact Int.dvd_add (ih (fun t ht => hf t (Nat.lt_succ_of_lt ht))) (hf n (Nat.lt_succ_self n))

theorem dvd_mul_l {d a : Int} (b : Int) (h : d ∣ a) : d ∣ a * b := by
  rcases h with ⟨k, rfl⟩
  exact ⟨k * b, Int.mul_assoc d k b⟩

theorem dvd_mul_r {d b : Int} (a : Int) (h : d ∣ b) : d ∣ a * b := by
  rcases h with ⟨k, rfl⟩
  exact ⟨a * k, by rw [Int.mul_left_comm]⟩

/-- Exact Mersenne telescoping identity for ANY sequence `v : Nat → Int` and `1 <= n <= p`:
    `sum_{t=0}^{n-1} 2^{p-1-t} (v (t+1) - 2 * v t) = 2^{p-n} * v n - 2^p * v 0`. -/
theorem mersenne_telescope_aux (p : Nat) (v : Nat → Int) :
    ∀ n, n ≤ p →
      sumRange n (fun t => (2 : Int) ^ (p - 1 - t) * (v (t + 1) - 2 * v t))
        = (2 : Int) ^ (p - n) * v n - (2 : Int) ^ p * v 0 := by
  intro n
  induction n with
  | zero =>
    intro _
    simp [sumRange]
  | succ n ih =>
    intro hle
    have hlt : n < p := Nat.lt_of_succ_le hle
    simp only [sumRange]
    rw [ih (Nat.le_of_lt hlt)]
    have hexp : p - n = (p - 1 - n) + 1 := by omega
    have hexp2 : p - 1 - n = p - (n + 1) := by omega
    have hpow : (2 : Int) ^ (p - n) = (2 : Int) ^ (p - 1 - n) * 2 := by
      rw [hexp, Int.pow_succ]
    rw [hpow, Int.mul_sub, ← hexp2]
    have hmul : (2 : Int) ^ (p - 1 - n) * (2 * v n) = (2 : Int) ^ (p - 1 - n) * 2 * v n := by
      rw [Int.mul_assoc]
    rw [hmul]
    omega

/-- Full periodic Mersenne telescoping identity for `p >= 1`:
    `sum_{t=0}^{p-1} 2^{p-1-t} (v ((t+1) % p) - 2 * v t) = -(2^p - 1) * v 0`. -/
theorem mersenne_telescope_periodic (p : Nat) (_hp : 0 < p) (v : Nat → Int) :
    sumRange p (fun t => (2 : Int) ^ (p - 1 - t) * (v ((t + 1) % p) - 2 * v t))
      = -((2 : Int) ^ p - 1) * v 0 := by
  let v' : Nat → Int := fun t => if t = p then v 0 else v t
  have heq :
      sumRange p (fun t => (2 : Int) ^ (p - 1 - t) * (v ((t + 1) % p) - 2 * v t))
      = sumRange p (fun t => (2 : Int) ^ (p - 1 - t) * (v' (t + 1) - 2 * v' t)) := by
    have hsub : ∀ n, n ≤ p →
        sumRange n (fun t => (2 : Int) ^ (p - 1 - t) * (v ((t + 1) % p) - 2 * v t))
        = sumRange n (fun t => (2 : Int) ^ (p - 1 - t) * (v' (t + 1) - 2 * v' t)) := by
      intro n
      induction n with
      | zero => intro _; rfl
      | succ n ih =>
        intro hle
        simp only [sumRange]
        rw [ih (Nat.le_of_lt hle)]
        have hnlt : n < p := Nat.lt_of_succ_le hle
        have hvt : v' n = v n := by
          simp [v', Nat.ne_of_lt hnlt]
        have hvt1 : v' (n + 1) = v ((n + 1) % p) := by
          by_cases hlast : n + 1 = p
          · simp [v', hlast, Nat.mod_self]
          · have hlt2 : n + 1 < p := Nat.lt_of_le_of_ne hle hlast
            simp [v', hlast, Nat.mod_eq_of_lt hlt2]
        rw [hvt, hvt1]
    exact hsub p (Nat.le_refl p)
  rw [heq, mersenne_telescope_aux p v' p (Nat.le_refl p)]
  have hv'0 : v' 0 = v 0 := by simp [v']
  have hv'p : v' p = v 0 := by simp [v']
  rw [Nat.sub_self, hv'p, hv'0, Int.pow_zero, Int.one_mul]
  rw [Int.neg_mul, Int.sub_mul, Int.one_mul]
  omega

/-- Conserved charge `Phi_{sigma, d}` of a transducer state `(aSh, cS, cP)`:
    `sum_{t=0}^{p-1} 2^{p-1-t} ((if ovf t then aSh t else 0) + cS t - cP t)`. -/
def phiCharge (p : Nat) (ovf : Nat → Bool) (aSh cS cP : Nat → Int) : Int :=
  sumRange p (fun t =>
    (2 : Int) ^ (p - 1 - t) * ((if ovf t then aSh t else 0) + (cS t - cP t)))

/-- **THEOREM 2 (Universal Mersenne Conserved-Charge Law)**:
    For ANY base `b`, period `p >= 1`, overflow schedule `ovf`, transition `tr`,
    and modulus `d` dividing BOTH `b - 1` and `2^p - 1`,
    `Phi(next state) ≡ Phi(current state) (mod d)` on EVERY edge of `A_{b, p, sigma}`! -/
theorem phiCharge_conserved (b p : Nat) (hp : 0 < p) (d : Int)
    (hdb : d ∣ ((b : Int) - 1))
    (hdm : d ∣ ((2 : Int) ^ p - 1))
    (tr : PeriodTransition b p) :
    d ∣ (phiCharge p tr.ovf tr.aNext tr.cSn tr.cPn
         - phiCharge p tr.ovf (fun t => tr.a ((t + 1) % p)) tr.cS tr.cP) := by
  have hPhaseSum : d ∣ sumRange p (fun t =>
      (2 : Int) ^ (p - 1 - t) *
        ((tr.aNext t + tr.bNext t - 2 * tr.a t - 2 * tr.bDig t)
         - ((tr.cS t - tr.cP t) - (tr.cSn t - tr.cPn t)))) := by
    apply sumRange_dvd
    intro t ht
    exact dvd_mul_r _ (phase_difference_mod b p d hdb tr t ht)
  have hBTele : d ∣ sumRange p (fun t =>
      (2 : Int) ^ (p - 1 - t) * (tr.bDig ((t + 1) % p) - 2 * tr.bDig t)) := by
    rw [mersenne_telescope_periodic p hp tr.bDig]
    exact dvd_mul_l _ (Int.dvd_neg.mpr hdm)
  have hATele : d ∣ sumRange p (fun t =>
      (2 : Int) ^ (p - 1 - t) * (tr.a ((t + 1) % p) - 2 * tr.a t)) := by
    rw [mersenne_telescope_periodic p hp tr.a]
    exact dvd_mul_l _ (Int.dvd_neg.mpr hdm)
  have hIdent :
      phiCharge p tr.ovf tr.aNext tr.cSn tr.cPn
        - phiCharge p tr.ovf (fun t => tr.a ((t + 1) % p)) tr.cS tr.cP
      = sumRange p (fun t =>
          (2 : Int) ^ (p - 1 - t) *
            ((tr.aNext t + tr.bNext t - 2 * tr.a t - 2 * tr.bDig t)
             - ((tr.cS t - tr.cP t) - (tr.cSn t - tr.cPn t))))
        - sumRange p (fun t =>
            (2 : Int) ^ (p - 1 - t) * (tr.a ((t + 1) % p) - 2 * tr.a t))
        - sumRange p (fun t =>
            (2 : Int) ^ (p - 1 - t) * (tr.bDig ((t + 1) % p) - 2 * tr.bDig t)) := by
    unfold phiCharge
    rw [← sumRange_sub, ← sumRange_sub, ← sumRange_sub]
    have hpt : ∀ n, n ≤ p →
        sumRange n (fun t =>
          (2 : Int) ^ (p - 1 - t) * ((if tr.ovf t = true then tr.aNext t else 0) + (tr.cSn t - tr.cPn t))
          - (2 : Int) ^ (p - 1 - t) * ((if tr.ovf t = true then tr.a ((t + 1) % p) else 0) + (tr.cS t - tr.cP t)))
        = sumRange n (fun t =>
          (2 : Int) ^ (p - 1 - t) *
            ((tr.aNext t + tr.bNext t - 2 * tr.a t - 2 * tr.bDig t)
             - ((tr.cS t - tr.cP t) - (tr.cSn t - tr.cPn t)))
          - (2 : Int) ^ (p - 1 - t) * (tr.a ((t + 1) % p) - 2 * tr.a t)
          - (2 : Int) ^ (p - 1 - t) * (tr.bDig ((t + 1) % p) - 2 * tr.bDig t)) := by
      intro n
      induction n with
      | zero => intro _; rfl
      | succ n ih =>
        intro hle
        have hlt : n < p := Nat.lt_of_succ_le hle
        simp only [sumRange]
        rw [ih (Nat.le_of_lt hlt)]
        congr 1
        have hbw := tr.b_wrap n hlt
        rw [hbw, ← Int.mul_sub, ← Int.mul_sub, ← Int.mul_sub]
        congr 1
        cases hov : tr.ovf n with
        | true => simp; omega
        | false =>
          have hna := tr.a_no_ovf n hlt hov
          simp [hna]
          omega
    exact hpt p (Nat.le_refl p)
  rw [hIdent]
  exact Int.dvd_sub (Int.dvd_sub hPhaseSum hATele) hBTele

/-- At the root state of A_{b, p, sigma}, every overflow slot holds digit `1`,
    `cS = 0`, and `cP(t) = 1` iff `ovf t = true`, so `Phi(root) = 0` identically! -/
theorem phiCharge_root_zero (p : Nat) (ovf : Nat → Bool) :
    phiCharge p ovf (fun _ => 1) (fun _ => 0) (fun t => if ovf t then 1 else 0) = 0 := by
  unfold phiCharge
  apply sumRange_zero
  intro t _
  cases h : ovf t <;> simp [h]

/-- Concrete Base-10 p=12 Mod-9 Carry-Selection Check (Corollary 2.1):
    All three reachable 1-digit self-loops of A_{10, 12, 0x888}
    (`cS = 0x4ad, 0xad4, 0xd4a`) satisfy `9 | rev_12(cS)`. -/
def revBits12 (mask : Nat) : Nat :=
  (List.range 12).foldl (fun acc t => acc + ((mask >>> t) &&& 1) * (2 ^ (11 - t))) 0

theorem base10_p12_selection_rule :
    revBits12 0x4ad % 9 = 0 ∧
    revBits12 0xad4 % 9 = 0 ∧
    revBits12 0xd4a % 9 = 0 := by
  decide

end Lychrel
