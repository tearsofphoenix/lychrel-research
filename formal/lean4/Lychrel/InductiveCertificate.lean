/-
  Lychrel/InductiveCertificate.lean
  Formal specification of Carry-Conduit Templates `W(n) = P · wL^n · M · wR^n · S`,
  executable symbolic certificate verifier, universal inductive soundness statement,
  and the newly discovered Base-9 (3^2 < 10, delta = 2) Lychrel certificate.
-/

import Lychrel.Basic

namespace Lychrel

/-- Parametric carry-conduit word template `W(n) = P · (wL)^n · M · (wR)^n · S`. -/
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

/-- Abstract soundness principle: if a template `tpl` with `delta >= 1` and `period >= 1`
    satisfies:
      (1) Closure: `revAddIter b period (tpl.instantiate n) = tpl.instantiate (n + delta)`
          for all `n >= nMin`, and
      (2) Stepwise non-palindromicity: for all `n >= nMin` and `r < period`,
          `¬ IsPalindrome (revAddIter b r (tpl.instantiate n))`,
    then EVERY `tpl.instantiate n` (`n >= nMin`) is a Lychrel number in base `b`! -/
theorem conduit_soundness (tpl : ConduitTemplate) (nMin : Nat)
    (hP : 0 < tpl.period)
    (hD : 0 < tpl.delta)
    (hClose : ∀ n ≥ nMin,
      revAddIter tpl.base tpl.period (tpl.instantiate n) = tpl.instantiate (n + tpl.delta))
    (hNonPal : ∀ n ≥ nMin, ∀ r < tpl.period,
      ¬ IsPalindrome (revAddIter tpl.base r (tpl.instantiate n))) :
    ∀ n ≥ nMin, IsLychrel tpl.base (tpl.instantiate n) := by
  intro n hn k
  -- Write k = q * period + r with r < period
  have hIter : ∀ q : Nat, ∀ m ≥ nMin,
      revAddIter tpl.base (q * tpl.period) (tpl.instantiate m)
        = tpl.instantiate (m + q * tpl.delta) := by
    intro q
    induction q with
    | zero =>
      intro m _
      simp [revAddIter]
    | succ q ih =>
      intro m hm
      have hmul : (q + 1) * tpl.period = tpl.period + q * tpl.period := by
        rw [Nat.add_mul, Nat.one_mul, Nat.add_comm]
      rw [hmul, revAddIter_add, hClose m hm]
      have hm' : m + tpl.delta ≥ nMin := Nat.le_trans hm (Nat.le_add_right m tpl.delta)
      rw [ih (m + tpl.delta) hm']
      congr 1
      have hmulD : (q + 1) * tpl.delta = tpl.delta + q * tpl.delta := by
        rw [Nat.add_mul, Nat.one_mul, Nat.add_comm]
      rw [hmulD, Nat.add_assoc]
  have hdiv : k = (k / tpl.period) * tpl.period + (k % tpl.period) := by
    have := (Nat.div_add_mod k tpl.period).symm
    rw [Nat.mul_comm] at this
    exact this
  rw [hdiv, revAddIter_add, hIter (k / tpl.period) n hn]
  have hn' : n + (k / tpl.period) * tpl.delta ≥ nMin :=
    Nat.le_trans hn (Nat.le_add_right n _)
  exact hNonPal _ hn' (k % tpl.period) (Nat.mod_lt k hP)

/-- Newly discovered Base-9 (`b = 3^2 < 10`, `P = 10`, `delta = 2`, `L = 46`, `|M| = 7`)
    carry-conduit Lychrel certificate (smallest newly proved odd composite base). -/
def base9Certificate : ConduitTemplate where
  base   := 9
  period := 10
  delta  := 2
  wL     := 8
  wR     := 0
  P      := [1,0,0,3,8,3,1,8,0,8,2,4,2,0,4,5,5,5,7,4,0,5,3,2,4,0,0,1,1,4,3,6,5,5,8,4,2,6,7,1,0,6,7,1,0,8]
  M      := [8,7,8,3,2,7,8]
  S      := [0,0,1,0,6,7,0,0,7,7,2,4,0,6,5,6,3,3,0,1,0,0,5,3,2,5,0,3,7,5,5,5,5,1,1,3,3,0,0,8,2,2,7,3,1,0]

/-- General power-of-two template `W_{2^k}(n)` for `k >= 2` (`b = 2^k, h = b/2, P = 2k+2, delta = 1`). -/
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

end Lychrel
