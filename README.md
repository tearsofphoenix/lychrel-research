# Lychrel Problem (196-Algorithm) — Carry Transducers, Mersenne Conservation Laws, Formal Proofs & GPU Research Suite

A rigorous, publication-ready investigation of the Lychrel / reverse-and-add problem ($T_b(x) = x + \operatorname{rev}_b(x)$) uniting **pure number theory**, **symbolic dynamics (SFTs)**, **automated theorem proving**, **zero-trust formal verification**, and **Apple Silicon Metal / NVIDIA A100 CUDA big-integer engines**.

- **AMS LaTeX Monograph**: [`paper/lychrel_carry_automata.tex`](paper/lychrel_carry_automata.tex) · Compiled 10-page PDF: [`paper/lychrel_carry_automata.pdf`](paper/lychrel_carry_automata.pdf)
- **Zero-Trust Verification Kernel**: [`formal/verify_kernel.py`](formal/verify_kernel.py) (zero external dependencies, 100% PASS in `< 1 s`)
- **Standalone Lean 4 Package**: [`formal/lean4/`](formal/lean4/) (zero-Mathlib Lean 4 `v4.14.0`)
- **Detailed Research Report**: [`RESEARCH_REPORT.md`](RESEARCH_REPORT.md)

## Headline Contributions (5 Pillars)

1. **Pure Number Theory & Algebraic Theorems (`theory/prove_analytic_theorems.py`, `theory/results/analytic_and_sft_theorems.json`)**
   - **Theorem 1 (Exact Mod-6 Classification of Period-2 Carry Transducers $\mathcal{A}_{b, 2, \sigma}$ for ALL $b \ge 4$):** Proves unconditionally via 3 elementary lemmas (injective-deterministic active core $h=0$, parity portal dichotomy, mod-3 conserved charge) that ALL $b \equiv 4 \pmod 6$ (including Base 10!) are finite DAGs at $p=2$, ALL $b \equiv 1 \pmod 6$ contain a unique isolated multi-digit pure cycle ($k \ge 2$), ALL even bases never have $k \ge 2$ cycles, and ALL odd bases never reach 1-digit self-loops.
   - **Theorem 2 (Universal Mersenne Conserved-Charge Law $\Phi_{\sigma, d}$):** For ANY base $b \ge 2$, period $p \ge 1$, non-empty overflow schedule $\sigma$, and divisor $d \mid \gcd(b-1, 2^p - 1)$, $\Phi_{\sigma, d}(a_{\mathrm{sh}}, c_S, c_P)$ is strictly conserved along every edge of $\mathcal{A}_{b, p, \sigma}$ and vanishes at the root. Yields the **Carry-Selection Rule** $d \mid \operatorname{rev}_p(c_S)$ (verified on all 3 Base-10 $p=12$ self-loops: $\operatorname{rev}_{12}(c_S) \in \{2898, 693, 1323\} \equiv 0 \pmod 9$) and the **Infinite-Base Obstruction**: whenever $b \equiv 1 \pmod{2^p - 1}$, ZERO reachable complementary 1-digit self-loops exist across ALL $2^p - 1$ schedules!
   - **Theorem 3 (All-$k \ge 1$ Symbolic Algebraic Induction for $b = 2^k$):** Complete closed-form affine-polynomial induction proving $W_{2^k}(m) \mapsto W_{2^k}(m+1)$ in $2k+2$ steps for ALL $k \ge 1$ and ALL $m \ge 0$.
   - **Theorem 6 (Carry-Coupled Growth Rate $\gamma(b)$):** Exact stationary carry probability $\pi_1 = 1/2$ for all $b \ge 2$ and closed-form Benford–Uniform integral $\gamma_{\mathrm{BU}}(b) = \frac{1}{b(\ln b)^2}\int_1^b \frac{(u+b)\ln(1+b/u)-b}{u}\,du = \frac{1}{2} - \frac{1}{\ln b} + O((\ln b)^{-2})$ matching empirical orbits across $b = 4 \dots 20$ within `1–2%`.

2. **Constructive Proofs: First Proof of Base 9 ($3^2 < 10$) & 19 Certified Bases (`theory/dfa_full_prover.c`, `theory/results/verified_proof_certificates.json`)**
   - Coupled Exact DFA-Outer + Depth-Free Markovian-Middle Prover automatically rediscovers Seal's (1996) sporadic bases (**11, 17, 26**) in `< 0.07 s` and proves **6 non-power-of-2 bases**:
     - **Base 9 ($3^2 < 10$, $\Delta = 2$)** — *genuine mathematical first among open bases smaller than Base 10!* ($P=10, L=46, |M|=7$, `8/0` wire, 534 middle nodes / `0.111 s`),
     - **Base 20** ($2^2 \cdot 5$, $P=8, L=91, |M|=27$), plus four additional newly proved composite bases: **Base 50** ($2 \cdot 5^2$), **Base 77** ($7 \cdot 11$, odd composite), **Base 98** ($2 \cdot 7^2$), and **Base 146** ($2 \cdot 73$).
   - Total certified catalog: **19 formally proved bases** ($2^1 \dots 2^{10}, 9, 11, 17, 20, 26, 50, 77, 98, 146$).

3. **Symbolic Dynamics SFT Atlas & Base-10 / Base-12 Exact No-Go (`theory/dfa_scc_prover.c`, `theory/results/base10_nogo_and_conduits.json`)**
   - Swept all **4,194,302** Base-10 overflow schedules ($p = 2 \dots 22$): **15 periods** ($p \in \{2,3,4,5,6,7,9,10,13,14,15,17,18,19,20\}$) are 100% exact finite DAGs (NO growing periodic outer block for ANY $L \ge 1, k \ge 1$).
   - Exact classification of Base-10 `p=8 (0xaa)` (`244,785` states, 0 truncation): 0 1-digit wires, exact girth $k_{\min} = 20$, two 20-cycles + 1,104-node positive-entropy SFT ($\lambda_{\max} = 1.053304, h = 0.07492\text{ bits/digit}$), proving an **exception-free Base-10 no-go for all $p \le 10$ and $1 \le k \le 19$**.
   - Cross-base positive-entropy SFTs in Base 5 (`p=5, 42 nodes, λ=1.0472`) and Base 6 (`p=6, 238 nodes, λ=1.2413`, enclosing Hughes's 2026 Base-6 self-loop), consecutive Base-12 DAG no-go ($p = 2 \dots 13$), and first clean Base-10 carry conduits at `p=11 (0x470, L=29)` and `p=12 (0x888, L=53, k=1 & k=9)`.

4. **Zero-Trust Formal Verification (`formal/`)**
   - [`formal/verify_kernel.py`](formal/verify_kernel.py): Standalone zero-dependency Python trusted kernel independently auditing all 19 constructive certificates symbolically (tracking exact wire threshold $n_{\min}$ and stepwise non-palindromicity), the all-$k$ $b=2^k$ algebraic induction, and Theorems 1 & 2 (`100% PASS`).
   - [`formal/lean4/`](formal/lean4/): Standalone zero-Mathlib Lean 4 (`v4.14.0`) package formalizing `Lychrel.Basic`, `Lychrel.MersenneInvariant`, and `Lychrel.InductiveCertificate` (including the Base-9 certificate).

5. **GPU Big-Integer Engines, Bulk Statistics & Zero-Shot Neural Collapse Alerts (`engine/`, `stats/`, `ml/`, `colab/`)**
   - Bit-exact Base-$10^9$ engines across C (`5.46 Gdig/s`), Apple Silicon Metal (`39.63 Gdig/s`), and NVIDIA A100 CUDA (`217.73 Gdig/s` at 500M digits, `166.19 Gdig/s` at 1B digits; $[1, 10^9]$ census in `58.895 s` finding `383,840,235` candidates = `38.3840%`; `196` evolved to 4,000,000 steps / 1.656M digits).
   - Persistent bulk non-uniformity ($\chi^2 = 206.0, p < 10^{-38}$ at 1M steps; $\chi^2 = 708.19, p < 10^{-146}$ at 4M steps) with exact $d \leftrightarrow 9-d$ symmetry, exponential boundary layer, and 5× non-expanding mirror-symmetry boost.
   - A100 BF16 `FoldedConvTransformer` (`0.8003` ROC-AUC on $L=5 \dots 12$) achieving **100% zero-shot `1.000` collapse alerts** one step before convergence up to the **119-digit, 261-step world record `1186060307891929990`**.

## Quick Reproduction

```bash
# 1. Run Zero-Trust Verification Kernel (audits all 19 bases + Theorems 1, 2, 3 in < 1s)
python3 formal/verify_kernel.py

# 2. Build Exact C DFA/SCC & Constructive Provers and Verify Theorems 1-5
clang -O3 -pthread theory/dfa_scc_prover.c -o theory/dfa_scc_prover
clang -O3 -pthread theory/dfa_full_prover.c -o theory/dfa_full_prover
clang -O3 -pthread theory/constructive_prover_c.c -o theory/constructive_prover_c
python3 theory/prove_analytic_theorems.py
python3 theory/certify_all_theorems.py

# 3. Compile AMS LaTeX Monograph
pdflatex -output-directory=paper paper/lychrel_carry_automata.tex
pdflatex -output-directory=paper paper/lychrel_carry_automata.tex

# 4. Run Local Big-Integer Engines, Statistics, ML & Master Figure
make -C engine
python3 engine/scaling_analysis.py
python3 stats/analyze_196_stats.py
python3 ml/train_lychrel_ml.py
python3 colab/generate_final_figures.py
```
