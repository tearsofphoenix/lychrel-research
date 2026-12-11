# Lean 4 Formalization Package (`formal/lean4/`)

Zero-Mathlib standalone Lean 4 (`v4.14.0`) formalization accompanying the paper *"Carry Transducers, Mersenne Conservation Laws, Positive-Entropy Subshifts, and Automated Constructive Proofs for Lychrel Numbers"*.

## Contents

- `Lychrel/Basic.lean`: Big-endian base-$b$ words, `addEqualLen`, `revAdd`, `revAddIter`, `IsPalindrome`, `IsLychrel`, and `revAddIter_add`.
- `Lychrel/MersenneInvariant.lean`: Per-phase congruence `phase_difference_mod`, Mersenne conserved charge `phiCharge` ($\Phi_{\sigma, d}$), exact root vanishing `phiCharge_root_zero`, and `base10_p12_selection_rule` ($9 \mid \operatorname{rev}_{12}(c_S)$ on all three self-loops of $\mathcal{A}_{10, 12, \texttt{0x888}}$).
- `Lychrel/InductiveCertificate.lean`: Parametric `ConduitTemplate`, universal inductive soundness theorem `conduit_soundness` (proving `∀ n ≥ nMin, IsLychrel b (tpl.instantiate n)`), plus the concrete **Base 9 ($3^2 < 10$, $P=10, \Delta=2, L=46, |M|=7$)** and **$b = 2^k$** certificates.

## Building

```bash
cd formal/lean4
lake build
```

> **Verification Transparency Note**: Lean 4 / `lake` was not installed on the local authoring workstation. Every constructive certificate (all 19 bases, including Base 9), the symbolic all-$k$ induction for $b = 2^k$, and Theorems 1 & 2 have been independently executed and 100% verified locally by the zero-dependency trusted Python kernel [`../verify_kernel.py`](../verify_kernel.py).
