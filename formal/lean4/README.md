# Lean 4 Formalization Package (`formal/lean4/`)

Zero-Mathlib standalone **Lean 4 (`v4.36.0`)** Palomar-compliant formalization accompanying the monograph *"Carry Transducers, Mersenne Conservation Laws, Positive-Entropy Subshifts, and Automated Constructive Proofs for Lychrel Numbers"*.

> **Verified Multi-Kernel Status**: Compiled cleanly via `lake clean && lake build` on **Lean 4 `v4.36.0`** (`module` system, declarative `lakefile.toml`, zero external dependencies) with **0 errors, 0 warnings, 0 `sorry` in `Lychrel/` and `Solution.lean`, 0 `native_decide`, and 0 custom axioms**. All **20 compared theorems** pass `lake comparator --paranoid` across **six independent kernels** (`Lean`, `leanchecker-paranoid`, `lean4lean`, `nanoda`, `con-leche`, and `con-ron`).

## Package Layout (Palomar Registry Ready)

- `lean-toolchain`: `leanprover/lean4:v4.36.0`
- `lakefile.toml` & `lake-manifest.json`: declarative Lake configuration with zero external package dependencies (`packages = []`).
- `Challenge.lean`: self-contained specification (302 lines, zero non-core imports) stating the 20 advertised theorems (`sorry`-stubbed for `lake comparator`).
- `Solution.lean`: thin module re-exporting the verified `Lychrel` library.
- `comparator.json`: `lake comparator` specification listing all 20 verified theorems and permitted axioms (`propext`, `Quot.sound`, `Classical.choice`).
- `formalization.yaml`: Palomar Registry metadata (`version: v0.4`).

## Contents & Kernel-Verified Theorems (20 Compared Theorems)

- `Lychrel/Basic.lean`: Big-endian base-$b$ digit words, `addEqualLen`, `revAdd`, `revAddIter`, `IsPalindrome`, `IsLychrel`, and `revAddIter_add`.
- `Lychrel/MersenneInvariant.lean` (3 compared theorems):
  - `phiCharge_conserved`: **Theorem 2 (Universal Mersenne Conserved-Charge Law)** for all bases $b \ge 2$, periods $p \ge 1$, overflow schedules $\sigma$, and $d \mid \gcd(b-1, 2^p - 1)$;
  - `phiCharge_root_zero`: exact root vanishing $\Phi_{\sigma,d}(r_\sigma) = 0$;
  - `base10_p12_selection_rule`: $9 \mid \operatorname{rev}_{12}(c_S)$ on all three reachable self-loops of $\mathcal{A}_{10, 12, \texttt{0x888}}$.
- `Lychrel/InductiveCertificate.lean` (17 compared theorems):
  - `conduit_soundness` (backed by `verifyCertificate_sound`): universal symbolic-reflection soundness proving `∀ n ≥ nMin, IsLychrel b (cert.instantiate n)` whenever the kernel-executable verifier `verifyCertificate` returns `true`;
  - **16 Concrete Kernel-Verified Lychrel Existence Theorems Across 15 Distinct Bases** (proved by pure kernel `by decide`, 0 `sorry`):
    - **5 Powers of Two**: `base2_is_lychrel`, `base4_is_lychrel`, `base8_is_lychrel`, `base16_is_lychrel`, `base32_is_lychrel`;
    - **100% of our 10 Non-Power-of-Two Bases**:
      - **`base6_is_lychrel`** ($b = 2 \cdot 3$, $P=12, \Delta=3$, `13343 0^n M_99 5^n 52443`, 109 digits at $n=0$, all $n \ge 0$) & **`base6_alt_is_lychrel`** (`133535 5^n M_98 0^n 003443`, 110 digits at $n=0$, all $n \ge 0$) — standalone zero-Mathlib proofs of both Base-6 families (first proved by T. B. Hughes, Nov. 2026, Lean 4 + Mathlib);
      - **`base9_is_lychrel`** ($b = 3^2 < 10$, $P=10, \Delta=2, L=46, |M|=7$, 101 base-9 digits at $n=1$, all $n \ge 1$; distinct compact family complementing Y. Kusayama's Oct. 2026 106-digit $m \ge 2$ family and `taco-jpg`'s Oct. 2026 family);
      - `base11_is_lychrel`, `base17_is_lychrel`, `base20_is_lychrel`, `base26_is_lychrel` (Seal 1996; Base 20 explicit cycle also published by `taco-jpg` & Kusayama, Oct.–Nov. 2026);
      - `base50_is_lychrel`, `base77_is_lychrel`, `base98_is_lychrel`, `base146_is_lychrel` (Bases 50, 98, 146 first proved by `mizopl`, Oct. 2026; Base 77 first proved by Y. Kusayama, Nov. 2026).

## Axiom Audit & 6-Kernel Verification

All 20 theorems use at most the three standard Lean axioms (`propext`, `Quot.sound`, `Classical.choice`):
- `Lychrel.phiCharge_conserved`: `[propext, Quot.sound]`
- `Lychrel.base10_p12_selection_rule`: `[propext]`
- `Lychrel.conduit_soundness` & all 16 `base*_is_lychrel` theorems: `[propext, Classical.choice, Quot.sound]`

## Building & Reproducing

```bash
export PATH="$HOME/.elan/bin:$PATH"
cd formal/lean4
lake clean && lake build
# On Linux (with bwrap):
lake comparator --paranoid
# On macOS (no bwrap):
lake comparator --paranoid --inadvisably-no-sandbox
```

All 20 constructive certificates (including Base 6 and $b = 64 \dots 1024$), the all-$k$ induction for $b = 2^k$, and the analytic theorems are also cross-audited in `< 1 s` by the zero-dependency Python kernel [`../verify_kernel.py`](../verify_kernel.py).
