# Lychrel Problem (196-Algorithm) — Carry Transducers, Mersenne Conservation Laws, Formal Proofs & GPU Research Suite

A rigorous, publication-ready investigation of the Lychrel / reverse-and-add problem ($T_b(x) = x + \operatorname{rev}_b(x)$) uniting **pure number theory**, **symbolic dynamics (SFTs)**, **automated theorem proving**, **zero-trust formal verification**, and **Apple Silicon Metal / NVIDIA A100 CUDA big-integer engines**.

- **AMS LaTeX Monograph**: [`paper/lychrel_carry_automata.tex`](paper/lychrel_carry_automata.tex) · Compiled 15-page PDF: [`paper/lychrel_carry_automata.pdf`](paper/lychrel_carry_automata.pdf)
- **Machine-Checked Lean 4 Package**: [`formal/lean4/`](formal/lean4/) (zero-Mathlib Lean 4 `v4.14.0`, **`lake build` 0 errors / 0 warnings / 0 `sorry` / 0 custom axioms**, kernel-verifying Theorem 2 + **14 concrete bases**)
- **Zero-Trust Verification Kernel**: [`formal/verify_kernel.py`](formal/verify_kernel.py) (zero external dependencies, 100% PASS in `< 1 s`)
- **Z3 Bit-Vector SMT Solvers ($k=1$ & $k \ge 2$)**: [`theory/z3_middle_solver.py`](theory/z3_middle_solver.py) · [`theory/z3_multidigit_wire_solver.py`](theory/z3_multidigit_wire_solver.py) · Results: [`theory/results/z3_smt_results.json`](theory/results/z3_smt_results.json)
- **Detailed Research Report**: [`RESEARCH_REPORT.md`](RESEARCH_REPORT.md)

## Headline Contributions (5 Pillars)

1. **100% Pure-Algebraic Number Theory & Obstruction Theorems (`theory/prove_analytic_theorems.py`, `theory/results/analytic_and_sft_theorems.json`)**
   - **Theorem 1 (Exact Mod-6 Classification of Period-2 Carry Transducers $\mathcal{A}_{b, 2, \sigma}$ for ALL $b \ge 4$):** Zero-computer algebraic proof via 3 elementary lemmas (injective-deterministic active core $h=0$, parity portal dichotomy, and closed-form alive-interval/two-sink mod-3 proof of Lemma 1.3) showing that ALL $b \equiv 4 \pmod 6$ (including Base 10!) are finite DAGs at $p=2$, ALL $b \equiv 1 \pmod 6$ contain a unique isolated multi-digit pure cycle ($k \ge 2$), ALL even bases never have $k \ge 2$ cycles, and ALL odd bases never reach 1-digit self-loops.
   - **Theorem 2 (Universal Mersenne Conserved-Charge Law $\Phi_{\sigma, d}$):** For ANY base $b \ge 2$, period $p \ge 1$, non-empty overflow schedule $\sigma$, and divisor $d \mid \gcd(b-1, 2^p - 1)$, $\Phi_{\sigma, d}(a_{\mathrm{sh}}, c_S, c_P)$ is strictly conserved along every edge of $\mathcal{A}_{b, p, \sigma}$ and vanishes at the root. Yields the **Complementary Carry-Selection Rule** $d \mid \operatorname{rev}_p(c_S)$ (verified on all 3 Base-10 $p=12$ self-loops: $\operatorname{rev}_{12}(c_S) \in \{2898, 693, 1323\} \equiv 0 \pmod 9$), the **Symmetric 1-Digit Wire Selection Rule** $d \mid \Delta_{\mathrm{out}} d_0$, and the **Infinite-Base Obstruction**: whenever $b \equiv 1 \pmod{2^p - 1}$, ZERO reachable complementary 1-digit self-loops exist across ALL $2^p - 1$ schedules!
   - **Theorem 4.6 (Stage-2 Mod-4 Eight-State Obstruction) & Corollary 4.7 (Exact Mod-12 Selection Law):** 100% pure-algebraic proof that for EVERY base $b = 4k$ ($k \ge 2$) at $P = 4, \Delta = 1$, the Stage-2 Markovian middle-block graph has **exact size 8** (`max_d = 2`) and zero even/odd center closures for ANY $|M| \ge 0$ — proving unconditionally that $P = 4, \Delta = 1$ templates can exist ONLY when **$b \equiv 2, 6 \pmod{12}$**!
   - **Theorem 3 (All-$k \ge 1$ Symbolic Algebraic Induction for $b = 2^k$) & Proposition 6.1 (Unbounded-$|M|$ Decidability & $\mathrm{PSPACE}$ Upper Bound):** Closed-form affine-polynomial induction proving $W_{2^k}(m) \mapsto W_{2^k}(m+1)$ in $2k+2$ steps for ALL $k \ge 1, m \ge 0$, plus a formal proof that middle-block closure for fixed $(b, P, \sigma)$ and unbounded $|M| \ge 0$ is unconditionally decidable in $\mathrm{PSPACE}$ (via the finite Stage-2 Markovian graph of size $\le (\Delta+1) 2^{2P} b^{4\Delta}$).
   - **Carry-Coupled Growth Rate $\gamma(b)$:** Exact stationary carry probability $\pi_1 = 1/2$ for all $b \ge 2$ and closed-form Benford–Uniform integral $\gamma_{\mathrm{BU}}(b) = \frac{1}{b(\ln b)^2}\int_1^b \frac{(u+b)\ln(1+b/u)-b}{u}\,du = \frac{1}{2} - \frac{1}{\ln b} + O((\ln b)^{-2})$ matching empirical orbits across $b = 4 \dots 20$ within `1–2%`.

2. **Constructive Proofs: First Proof of Base 9 ($3^2 < 10$) & 19 Certified Bases (`theory/dfa_full_prover.c`, `theory/results/verified_proof_certificates.json`)**
   - Coupled Exact DFA-Outer + Depth-Free Markovian-Middle Prover automatically rediscovers Seal's (1996) sporadic bases (**11, 17, 26**) in `< 0.07 s` and proves **6 non-power-of-2 bases**:
     - **Base 9 ($3^2 < 10$, $\Delta = 2$)** — *genuine mathematical first among open bases smaller than Base 10!* ($P=10, L=46, |M|=7$, `8/0` wire, 534 middle nodes / `0.111 s`),
     - **Base 20** ($2^2 \cdot 5$, $P=8, L=91, |M|=27$), plus four additional newly proved composite bases: **Base 50** ($2 \cdot 5^2$), **Base 77** ($7 \cdot 11$, odd composite), **Base 98** ($2 \cdot 7^2$), and **Base 146** ($2 \cdot 73$).
   - Total certified catalog: **19 formally proved bases** ($2^1 \dots 2^{10}, 9, 11, 17, 20, 26, 50, 77, 98, 146$).

3. **Symbolic Dynamics SFT Atlas, Odd-Prime $b \in \{3, 5, 7\}$ Refutations & General $k$-Digit Wire Z3 SMT Bounds (`theory/dfa_scc_prover.c`, `theory/z3_middle_solver.py`, `theory/z3_multidigit_wire_solver.py`)**
   - Swept all **4,194,302** Base-10 overflow schedules ($p = 2 \dots 22$): **15 periods** ($p \in \{2,3,4,5,6,7,9,10,13,14,15,17,18,19,20\}$) are 100% exact finite DAGs (NO growing periodic outer block for ANY $L \ge 1, k \ge 1$).
   - Exact classification of Base-10 `p=8 (0xaa)` (`244,785` states, 0 truncation): 0 1-digit wires, exact girth $k_{\min} = 20$, two 20-cycles + 1,104-node positive-entropy SFT ($\lambda_{\max} = 1.053304, h = 0.07492\text{ bits/digit}$), proving an **exception-free Base-10 no-go for all $p \le 10$ and $1 \le k \le 19$**.
   - **Exhaustive Odd-Prime $b \in \{3, 5, 7\}$ & Cross-Base Refutations:**
     - **Base 3 ($p = 2 \dots 22$, all 4,194,302 schedules):** 15 exact finite-DAG periods ($p \in \{2,3,4,6,7,9,11,12,13,14,17,18,19,21,22\}$), **ZERO multi-digit wires ($k \ge 2$)** anywhere in $p \le 22$, and **ALL 6 `p=5` conduits exhaustively dead at $P = 10, \Delta = 3$** (`dead=6, trunc=0`, `495,085` nodes) for arbitrary $|M| \ge 0$;
     - **Base 5 ($p = 2 \dots 14$, 16,382 masks, 0 truncation):** zero symmetric conduits, zero complementary conduits for $p \ne 8$, all 6 `p=8` conduits exhaustively dead at $P = 16$ (`dead=6, trunc=0`), and `p=5 (0x12)` 42-node SFT decomposed into exactly 3 elementary cycles (two $k=13$ + one $k=36$);
     - **Base 7 ($p = 2 \dots 14$, 0 truncation):** ALL 1-digit conduits for $p \le 11$ (`p=3, 6, 9`) PLUS `p=12 (0x924)` are **100% exhaustively dead** (`trunc=0`) for arbitrary $|M| \ge 0$;
     - Plus Base 12 consecutive DAG no-go ($p = 2 \dots 13$), Base 18 `p=5` `dead=2, trunc=0`, and `comp1 = 0` for $p \le 10$ across Bases `13, 15, 19, 21, 22, 23`.
   - **Z3 Bit-Vector (`QF_BV`) SMT Middle-Block Bounds for $k=1$ and $k \ge 2$ Wires (`theory/results/z3_smt_results.json`):** Sanity-verified by rediscovering Base-9 $M_9 = \texttt{8783278}$ (`0.168 s` / `0.631 s`). Proves **100% UNSAT** (`0 SAT, 0 UNKNOWN`) for:
     - **Base 10:** ALL FOUR minimal-period 1-digit conduits (`0x470` $P=22$, all 3 `0x888` $P=24$) for **$1 \le |M| \le 30$**, PLUS the isolated **`p=12 (0x888)` $k=9$ pure wire** ($P=72$) for **$0 \le |M| \le 10$**;
     - **Base 3 & Base 7 ($k=1$):** Base-3 `p=5 (0x13)` double period $P=20$ (both conduits) for $1 \le |M| \le 20$, Base-3 `p=8 (0x9b)` for $1 \le |M| \le 25$, Base-7 `p=3 (0x4)` for $1 \le |M| \le 30$, Base-7 `p=12 (0x924)` for $1 \le |M| \le 25$, and Base-7 `p=12 (0xd48)` for $1 \le |M| \le 12$;
     - **Multi-Digit Wires ($k \ge 2$):** Base-7 `p=2 (k=6, P=24)` for **$0 \le |M| \le 25$** (and finite-horizon no-closure UNSAT $1 \le |M| \le 10$), Base-5 `p=2 (k=8, P=32)` for **$0 \le |M| \le 15$** (no-closure UNSAT $1 \le |M| \le 10$), **BOTH** Base-5 `p=5 (0x12)` SFT $k=13$ elementary cycles ($P=65$) for **$0 \le |M| \le 15$**, and Base 13 ($k=5$) & Base 19 ($k=4$) for **$0 \le |M| \le 12$**.

4. **Zero-Trust Formal Verification: Real Lean 4 (`v4.14.0`) + Python Kernel (`formal/`)**
   - [`formal/lean4/`](formal/lean4/): Standalone zero-Mathlib **Lean 4 (`v4.14.0`)** package compiled cleanly via `lake build` with **0 errors, 0 warnings, 0 `sorry`, 0 `native_decide`, 0 custom axioms** (`#print axioms` audited). Kernel-verifies **Theorem 2** (`phiCharge_conserved`, `base10_p12_selection_rule`), universal symbolic reflection soundness (`verifyCertificate_sound`), AND **14 concrete Lychrel bases** (`2, 4, 8, 16, 32` + **100% of our 9 non-power-of-two bases**: `9, 11, 17, 20, 26, 50, 77, 98, 146`) by pure kernel `by decide` for ALL $n \ge n_{\min}$.
   - [`formal/verify_kernel.py`](formal/verify_kernel.py): Standalone zero-dependency Python trusted kernel independently auditing all 19 constructive certificates symbolically, the all-$k$ $b=2^k$ algebraic induction, and Theorems 1, 2 & Stage-2 Mod-4 (`100% PASS` in `< 1 s`).

5. **GPU Big-Integer Engines, Bulk Statistics & Zero-Shot Neural Collapse Alerts (`engine/`, `stats/`, `ml/`, `colab/`)**
   - Bit-exact Base-$10^9$ engines across C (`5.46 Gdig/s`), Apple Silicon Metal (`39.63 Gdig/s`), and NVIDIA A100 CUDA (`217.73 Gdig/s` at 500M digits, `166.19 Gdig/s` at 1B digits; $[1, 10^9]$ census in `58.895 s` finding `383,840,235` candidates = `38.3840%`; `196` evolved to 4,000,000 steps / 1.656M digits).
   - Persistent bulk non-uniformity ($\chi^2 = 206.0, p < 10^{-38}$ at 1M steps; $\chi^2 = 708.19, p < 10^{-146}$ at 4M steps) with exact $d \leftrightarrow 9-d$ symmetry, exponential boundary layer, and 5× non-expanding mirror-symmetry boost.
   - A100 BF16 `FoldedConvTransformer` (`0.8003` ROC-AUC on $L=5 \dots 12$) achieving **100% zero-shot `1.000` collapse alerts** one step before convergence up to the **119-digit, 261-step world record `1186060307891929990`**.

## Quick Reproduction

```bash
# 1. Build & Kernel-Verify Lean 4 (v4.14.0) 0-Sorry Proofs (Theorem 2 + 14 Bases)
(cd formal/lean4 && lake build)

# 2. Run Zero-Trust Python Verification Kernel (audits all 19 bases + Theorems 1, 2, 3 in < 1s)
python3 formal/verify_kernel.py

# 3. Build Exact C DFA/SCC & Constructive Provers and Verify Analytic & Refutation Theorems
clang -O3 -pthread theory/dfa_scc_prover.c -o theory/dfa_scc_prover
clang -O3 -pthread theory/dfa_full_prover.c -o theory/dfa_full_prover
clang -O3 -pthread theory/constructive_prover_c.c -o theory/constructive_prover_c
python3 theory/prove_analytic_theorems.py
python3 theory/certify_all_theorems.py

# 4. Run Z3 Bit-Vector SMT Checks (k=1 Base-9 Sanity + General k-Digit Wire Solver)
python3 theory/z3_middle_solver.py --sanity
python3 theory/z3_multidigit_wire_solver.py --base 7 --P 1 --U 436230 --V 502164 --S 4 --full-p 24 --min-m 0 --max-m 5

# 5. Compile 15-Page AMS LaTeX Monograph
pdflatex -output-directory=paper paper/lychrel_carry_automata.tex
pdflatex -output-directory=paper paper/lychrel_carry_automata.tex

# 6. Run Local Big-Integer Engines, Statistics, ML & Master Figure
make -C engine
python3 engine/scaling_analysis.py
python3 stats/analyze_196_stats.py
python3 ml/train_lychrel_ml.py
python3 colab/generate_final_figures.py
```
