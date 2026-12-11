/-
  Lychrel/Basic.lean
  Core definitions of base-b digit strings, reverse-and-add iteration,
  palindromes, Lychrel words, and verified block-addition / carry-wire lemmas
  in pure Lean 4 (zero external dependencies).
-/

module

@[expose] public section

namespace Lychrel

/-- Big-endian base-b digit word. -/
abbrev Word := List Nat

/-- Palindrome predicate on digit words. -/
def IsPalindrome (w : Word) : Prop :=
  w = w.reverse

/-- Low-level little-endian accumulator loop for `addEqualLen`. -/
def addRevLoop (b : Nat) : Word → Word → Nat → Word → Word × Nat
  | x :: rx', y :: ry', carry, acc =>
    let s := x + y + carry
    addRevLoop b rx' ry' (s / b) ((s % b) :: acc)
  | _, _, carry, acc => (acc, carry)

/-- Big-endian addition of two equal-length digit words with incoming carry `c`.
    Returns `(sum_word, carry_out)` without prepending the overflow bit. -/
def addEqualLen (b : Nat) (xs ys : Word) (c : Nat) : Word × Nat :=
  addRevLoop b xs.reverse ys.reverse c []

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

/-- Shifting the accumulator out of `addRevLoop`. -/
theorem addRevLoop_acc (b : Nat) (rx ry : Word) (c : Nat) (acc : Word) :
    addRevLoop b rx ry c acc =
      let r := addRevLoop b rx ry c []
      (r.1 ++ acc, r.2) := by
  induction rx generalizing ry c acc with
  | nil => simp [addRevLoop]
  | cons x rx' ih =>
    cases ry with
    | nil => simp [addRevLoop]
    | cons y ry' =>
      simp only [addRevLoop]
      rw [ih ry' ((x + y + c) / b) (((x + y + c) % b) :: acc)]
      rw [ih ry' ((x + y + c) / b) [((x + y + c) % b)]]
      simp [List.append_assoc]

/-- Concatenation lemma for `addRevLoop` (little-endian order). -/
theorem addRevLoop_append (b : Nat) (rx1 rx2 ry1 ry2 : Word) (c : Nat) (acc : Word)
    (hlen : rx1.length = ry1.length) :
    addRevLoop b (rx1 ++ rx2) (ry1 ++ ry2) c acc =
      let r1 := addRevLoop b rx1 ry1 c acc
      addRevLoop b rx2 ry2 r1.2 r1.1 := by
  induction rx1 generalizing ry1 c acc with
  | nil =>
    cases ry1 with
    | nil => simp [addRevLoop]
    | cons _ _ => simp at hlen
  | cons x rx1' ih =>
    cases ry1 with
    | nil => simp at hlen
    | cons y ry1' =>
      simp only [List.length_cons, Nat.succ.injEq] at hlen
      simp only [List.cons_append, addRevLoop]
      exact ih ry1' ((x + y + c) / b) (((x + y + c) % b) :: acc) hlen

/-- **Block Concatenation Theorem for `addEqualLen`**:
    Adding `(x1 ++ x2)` and `(y1 ++ y2)` (with `|x2| = |y2|`) splits cleanly at the block
    boundary via the intermediate carry `r2.2`! -/
theorem addEqualLen_append (b : Nat) (x1 x2 y1 y2 : Word) (c : Nat)
    (hlen2 : x2.length = y2.length) :
    addEqualLen b (x1 ++ x2) (y1 ++ y2) c =
      let r2 := addEqualLen b x2 y2 c
      let r1 := addEqualLen b x1 y1 r2.2
      (r1.1 ++ r2.1, r1.2) := by
  unfold addEqualLen
  rw [List.reverse_append, List.reverse_append]
  have hrev : x2.reverse.length = y2.reverse.length := by simp [hlen2]
  rw [addRevLoop_append b x2.reverse x1.reverse y2.reverse y1.reverse c [] hrev]
  rw [addRevLoop_acc]

/-- **Universal Carry-Wire Lemma for `addRevLoop` (Valid for ALL `n : Nat`)**:
    If `(w1 + w2 + c) / b = c`, then adding `replicate n w1` and `replicate n w2`
    with incoming carry `c` preserves carry `c` across ALL `n` digits and emits
    `replicate n ((w1 + w2 + c) % b)`! -/
theorem replicate_append_singleton {α : Type} (n : Nat) (x : α) :
    List.replicate n x ++ [x] = x :: List.replicate n x := by
  induction n with
  | zero => rfl
  | succ n ih =>
    simp only [List.replicate_succ, List.cons_append]
    exact congrArg (List.cons x) ih

theorem addRevLoop_replicate (b w1 w2 c : Nat)
    (hcarry : (w1 + w2 + c) / b = c) :
    ∀ n acc, addRevLoop b (List.replicate n w1) (List.replicate n w2) c acc =
      (List.replicate n ((w1 + w2 + c) % b) ++ acc, c) := by
  intro n
  induction n with
  | zero =>
    intro acc
    simp [addRevLoop]
  | succ n ih =>
    intro acc
    simp only [List.replicate_succ, addRevLoop, hcarry]
    rw [ih (((w1 + w2 + c) % b) :: acc)]
    have hrep : List.replicate n ((w1 + w2 + c) % b) ++ ((w1 + w2 + c) % b) :: acc
        = (List.replicate n ((w1 + w2 + c) % b) ++ [(w1 + w2 + c) % b]) ++ acc := by
      simp [List.append_assoc]
    rw [hrep, replicate_append_singleton]

/-- **Universal Carry-Wire Lemma for `addEqualLen` (Valid for ALL `n : Nat`)**. -/
theorem addEqualLen_replicate (b w1 w2 c : Nat) (n : Nat)
    (hcarry : (w1 + w2 + c) / b = c) :
    addEqualLen b (List.replicate n w1) (List.replicate n w2) c =
      (List.replicate n ((w1 + w2 + c) % b), c) := by
  unfold addEqualLen
  rw [List.reverse_replicate, List.reverse_replicate, addRevLoop_replicate b w1 w2 c hcarry n []]
  simp

/-- Simple non-palindrome witness: if `w` starts with `P`, ends with `S` (`|P| = |S|`),
    and `P ≠ S.reverse`, then `w` is NOT a palindrome! -/
theorem not_palindrome_of_outer (P mid S : Word)
    (hlen : P.length = S.length) (hne : P ≠ S.reverse) :
    ¬ IsPalindrome (P ++ mid ++ S) := by
  intro hpal
  unfold IsPalindrome at hpal
  have hrev : (P ++ mid ++ S).reverse = S.reverse ++ mid.reverse ++ P.reverse := by
    simp [List.reverse_append, List.append_assoc]
  rw [hrev, List.append_assoc, List.append_assoc] at hpal
  have hlen' : P.length = S.reverse.length := by simp [hlen]
  have htake := congrArg (List.take P.length) hpal
  rw [List.take_left] at htake
  rw [hlen', List.take_left] at htake
  exact hne htake

/-- Second non-palindrome witness: if `|P| = |S|`, `n >= 1`, and `wL ≠ wR`,
    then `P ++ replicate n wL ++ M ++ replicate n wR ++ S` is NOT a palindrome! -/
theorem not_palindrome_of_wires (P M S : Word) (wL wR n : Nat)
    (hlen : P.length = S.length) (hn : 1 ≤ n) (hne : wL ≠ wR) :
    ¬ IsPalindrome (P ++ List.replicate n wL ++ M ++ List.replicate n wR ++ S) := by
  intro hpal
  unfold IsPalindrome at hpal
  rcases Nat.exists_eq_add_of_le hn with ⟨k, rfl⟩
  rw [Nat.add_comm] at hpal
  have hrepR : List.replicate (k + 1) wR = List.replicate k wR ++ [wR] := by
    rw [List.replicate_succ, ← replicate_append_singleton]
  have hL : P ++ List.replicate (k + 1) wL ++ M ++ List.replicate (k + 1) wR ++ S
      = (P ++ [wL]) ++ (List.replicate k wL ++ M ++ List.replicate k wR) ++ ([wR] ++ S) := by
    rw [hrepR]
    simp [List.replicate_succ, List.append_assoc]
  rw [hL] at hpal
  have hne' : P ++ [wL] ≠ ([wR] ++ S).reverse := by
    intro heq
    have hrev : ([wR] ++ S).reverse = S.reverse ++ [wR] := by simp
    rw [hrev] at heq
    have hlen' : P.length = S.reverse.length := by simp [hlen]
    have hdrop := congrArg (List.drop P.length) heq
    rw [List.drop_left] at hdrop
    rw [hlen', List.drop_left] at hdrop
    simp at hdrop
    exact hne hdrop
  have hlen'' : (P ++ [wL]).length = ([wR] ++ S).length := by simp [hlen]
  exact not_palindrome_of_outer (P ++ [wL]) (List.replicate k wL ++ M ++ List.replicate k wR) ([wR] ++ S) hlen'' hne' hpal

end Lychrel
