/-
  Lychrel/Basic.lean
  Core definitions of base-b digit strings, reverse-and-add iteration,
  palindromes, and Lychrel words in pure Lean 4 (zero external dependencies).
-/

namespace Lychrel

/-- Big-endian base-b digit word. -/
abbrev Word := List Nat

/-- Validity predicate: all digits lie in `[0, b)` and leading digit is nonzero. -/
def ValidWord (b : Nat) (w : Word) : Prop :=
  (∀ d ∈ w, d < b) ∧ match w with
    | [] => False
    | d :: _ => 0 < d

/-- Palindrome predicate on digit words. -/
def IsPalindrome (w : Word) : Prop :=
  w = w.reverse

/-- Big-endian addition of two equal-length digit words with incoming carry `c`.
    Returns `(sum_word, carry_out)` without prepending the overflow bit. -/
def addEqualLen (b : Nat) (xs ys : Word) (c : Nat) : Word × Nat :=
  let rec go (rx ry : Word) (carry : Nat) (acc : Word) : Word × Nat :=
    match rx, ry with
    | x :: rx', y :: ry' =>
      let s := x + y + carry
      go rx' ry' (s / b) ((s % b) :: acc)
    | _, _ => (acc, carry)
  go xs.reverse ys.reverse c []

/-- One base-b reverse-and-add step on a big-endian digit word `w`. -/
def revAdd (b : Nat) (w : Word) : Word :=
  let (sumW, ovf) := addEqualLen b w w.reverse 0
  if ovf = 0 then sumW else ovf :: sumW

/-- `k`-fold iterate of `revAdd b`. -/
def revAddIter (b : Nat) : Nat → Word → Word
  | 0, w => w
  | k + 1, w => revAddIter b k (revAdd b w)

/-- A word `w` is a Lychrel number in base `b` if NO forward iterate `revAddIter b k w`
    is a palindrome (for all `k : Nat`). -/
def IsLychrel (b : Nat) (w : Word) : Prop :=
  ∀ k : Nat, ¬ IsPalindrome (revAddIter b k w)

/-- Additive composition of `revAddIter`. -/
theorem revAddIter_add (b : Nat) (m n : Nat) (w : Word) :
    revAddIter b (m + n) w = revAddIter b n (revAddIter b m w) := by
  induction m generalizing w with
  | zero => simp [revAddIter]
  | succ m ih =>
    rw [Nat.succ_add]
    exact ih (revAdd b w)

end Lychrel
