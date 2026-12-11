# Lean 4 Formalization Package (`formal/lean4/`)

Zero-Mathlib standalone **Lean 4 (`v4.14.0`)** formalization accompanying the monograph *"Carry Transducers, Mersenne Conservation Laws, Positive-Entropy Subshifts, and Automated Constructive Proofs for Lychrel Numbers"*.

> **Verified Build Status**: Compiled cleanly via `lake clean && lake build` on **Lean 4 `v4.14.0`** with **0 errors, 0 warnings, 0 `sorry`, 0 `native_decide`, and 0 custom axioms**.

## Contents & Kernel-Verified Theorems

- `Lychrel/Basic.lean`: Big-endian base-$b$ digit words, `addEqualLen`, `revAdd`, `revAddIter`, `IsPalindrome`, `IsLychrel`, and `revAddIter_add`.
- `Lychrel/MersenneInvariant.lean`:
  - `phase_difference_mod`: per-phase carry-difference congruence modulo $d \mid \gcd(b-1, 2^p-1)$;
  - `phiCharge_conserved`: **Theorem 2 (Universal Mersenne Conserved-Charge Law)**;
  - `phiCharge_root_zero`: exact root vanishing $\Phi_{\sigma,d}(r_\sigma) = 0$;
  - `base10_p12_selection_rule`: $9 \mid \operatorname{rev}_{12}(c_S)$ on all three reachable self-loops of $\mathcal{A}_{10, 12, \texttt{0x888}}$.
- `Lychrel/InductiveCertificate.lean`:
  - `verifyCertificate_sound`: universal symbolic-reflection soundness proving `∀ n ≥ nMin, IsLychrel b (cert.instantiate n)` whenever the kernel-executable verifier `verifyCertificate` returns `true`;
  - **14 Concrete Kernel-Verified Lychrel Existence Theorems** (proved by pure kernel `by decide`, 0 `sorry`):
    - **5 Powers of Two**: `base2_is_lychrel`, `base4_is_lychrel`, `base8_is_lychrel`, `base16_is_lychrel`, `base32_is_lychrel`;
    - **100% of our 9 Non-Power-of-Two Bases**:
      - **`base9_is_lychrel`** ($b = 3^2 < 10$, $P=10, \Delta=2, L=46, |M|=7$, all $n \ge 1$),
      - `base11_is_lychrel`, `base17_is_lychrel`, `base20_is_lychrel`, `base26_is_lychrel`,
      - **`base50_is_lychrel`**, **`base77_is_lychrel`**, **`base98_is_lychrel`**, **`base146_is_lychrel`**.

## Axiom Audit (`#print axioms`)

- `Lychrel.phiCharge_conserved`: `[propext, Quot.sound]`
- `Lychrel.base10_p12_selection_rule`: `[propext]`
- `Lychrel.verifyCertificate_sound` & all 14 `base*_is_lychrel` theorems: `[propext, Classical.choice, Quot.sound]`

## Building & Reproducing

```bash
export PATH="$HOME/.elan/bin:$PATH"
cd formal/lean4
lake clean && lake build
```

All 19 constructive certificates (including $b = 64 \dots 1024$), the all-$k$ induction for $b = 2^k$, and the analytic theorems are also cross-audited in `< 1 s` by the zero-dependency Python kernel [`../verify_kernel.py`](../verify_kernel.py).
