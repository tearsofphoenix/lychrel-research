# Cover Letter — *Experimental Mathematics* (Taylor & Francis)

**Manuscript Title:** *Carry Transducers, Mersenne Conservation Laws, Positive-Entropy Subshifts, and Automated Constructive Proofs for Lychrel Numbers*  
**Author:** Isaac Liu (Panda Intelligence Software LTD; ORCID: `0009-0003-7255-9217`; `i@pandacat.ai`)  
**Target Journal:** *Experimental Mathematics* (Taylor & Francis)  
**MSC (2020):** 11A63 (Primary); 37B10, 68Q45, 11Y55 (Secondary)  
**Permanent Code & Proof Archive:** [https://github.com/tearsofphoenix/lychrel-research](https://github.com/tearsofphoenix/lychrel-research) · Zenodo DOI: [10.5281/zenodo.25089638](https://doi.org/10.5281/zenodo.25089638) (Concept DOI: [10.5281/zenodo.25089637](https://doi.org/10.5281/zenodo.25089637))

---

## Ready-to-Paste Cover Letter

Dear Professor Kasprzyk and Members of the Editorial Board,

I am pleased to submit the manuscript *"Carry Transducers, Mersenne Conservation Laws, Positive-Entropy Subshifts, and Automated Constructive Proofs for Lychrel Numbers"* for consideration for publication in *Experimental Mathematics*.

Following a wave of late-2026 computational discoveries of base-$b$ Lychrel families (including Kusayama's Base-9 and Base-77 families, mizopl's Bases 50, 98, and 146, taco-jpg's Base-20 and Base-9 constructions, and Hughes's Base-6 breakthrough), this work develops a unified **algebraic, symbolic-dynamical, and multi-kernel formally verified framework** for reverse-and-add carry dynamics ($T_b(x) = x + \operatorname{rev}_b(x)$) by factoring periodic growing templates into an outer carry transducer $\mathcal{A}_{b,p,\sigma}$ and a depth-free Markovian middle-block automaton $\mathcal{M}_{b,P,\sigma}$.

The paper bridges pure number theory, large-scale exact computation, and formal verification—a synthesis squarely aligned with the mission of *Experimental Mathematics*. Our principal original contributions are:

1. **Zero-Computer Universal Algebraic Theorems (Theorems 1, 2, 4.7, 3, and Proposition 6.1):**
   - *Exact Mod-6 Classification at Period $p = 2$ (Theorem 1):* A self-contained, zero-computer proof for all bases $b \ge 4$ showing that the active core of $\mathcal{A}_{b,2,\sigma}$ is injective-deterministic ($h = 0$), every $b \equiv 4 \pmod 6$ (including Base 10) is a finite DAG, and every $b \equiv 1 \pmod 6$ possesses a unique isolated multi-digit cycle.
   - *Universal Mersenne Conserved-Charge Law (Theorem 2, machine-checked in Lean 4):* For every $b \ge 2$, $p \ge 1$, overflow schedule $\sigma$, and $d \mid \gcd(b-1, 2^p - 1)$, a weighted carry-digit invariant $\Phi_{\sigma,d}$ is strictly conserved on every edge of $\mathcal{A}_{b,p,\sigma}$ and vanishes at the root, yielding sharp selection rules ($d \mid \operatorname{rev}_p(c_S)$ and $d \mid \Delta_{\mathrm{out}} d_0$) and an infinite-base obstruction whenever $b \equiv 1 \pmod{2^p - 1}$.
   - *Stage-2 Mod-4 Eight-State Obstruction (Theorem 4.7 & Corollary 4.8):* A pure-algebraic proof that for every $b = 4k$ ($k \ge 2$), the Stage-2 middle-block graph at $P = 4, \Delta = 1$ collapses to exactly 8 states with zero closures for any $|M| \ge 0$, proving unconditionally that $P = 4, \Delta = 1$ complementary templates (such as $b \in \{26, 50, 98, 146\}$) can exist only when $b \equiv 2, 6 \pmod{12}$.
   - *Uniform All-$k$ Induction & Decidability:* A closed-form symbolic induction for all $b = 2^k$ ($k \ge 1$) of period $2k + 2$ (Theorem 3) and a proof that unbounded-$|M|$ middle-block closure is decidable in $\mathrm{PSPACE}$ (Proposition 6.1).

2. **Lossless 64-Bit Bitpacked Stage-2 Prover, Compact Base 9, and Exhaustive Refutations:**
   - Our 12-thread lossless 64-bit bitpacked Stage-2 BFS prover (`theory/bitpacked_stage2_prover.c`) independently rediscovers *both* Base-6 $P = 12, \Delta = 3$ families from scratch in 12.25–13.64 s across $48{,}122{,}399$ exact Markov states—a **5.98× state-space reduction** compared with Hughes's $287.7\text{M}$-state BFS—while proving all six remaining $p = 6$ conduits exhaustively dead.
   - We establish a **100% exhaustive, arbitrary-$|M|$ refutation of Base 3 for all outer periods $p \le 14$** (exhausting all five cyclic shifts of $p = 8$ across $454{,}120{,}649$ exact Markov states in 43.7 s, plus all $p = 5$ and $p = 10$ conduits), alongside exact refutations for Base 5 ($p \le 14$), Base 7 ($p \le 11$ and $p = 12$, `0x924`), Base 12 ($p \le 13$), Base 14 ($p \le 7, P \le 14$), and all 53 odd primes $b \le 251$ at $\Delta = 1, P \le 12$ outside $\{11, 17\}$.
   - Sweeping all $4{,}194{,}302$ Base-10 schedules ($p = 2 \dots 22$) yields 15 exact finite-DAG periods, a positive-entropy SFT atlas (e.g., Base-10 `p=8, 0xaa` with girth $k_{\min} = 20$ and $\lambda_{\max} = 1.053304$), an exception-free Base-10 no-go for all $p \le 10$ and all multi-digit wire widths $1 \le k \le 19$, and Z3 `QF_BV` middle-block bounds up to $|M| \le 30$ (including $k \ge 2$ wires).
   - Alongside full credit to concurrent 2026 proofs (Kusayama, mizopl, taco-jpg, Hughes), we exhibit and kernel-certify a distinct, compact $n \ge 1$ Base-9 family ($P = 10, \Delta = 2, L = 46, |M| = 7$, 101 base-9 digits at $n = 1$) and an empirically calibrated Benford–Uniform growth law $\gamma_{\mathrm{BU}}(b)$ validated against GPU big-integer trajectories up to 4,000,000 steps.

3. **Zero-Mathlib Lean 4 (`v4.36.0`) Six-Kernel Formalization:**
   - All formal results are packaged as a standalone, zero-Mathlib **Lean 4 (`v4.36.0`)** library (`formal/lean4/`) using Lean 4's `module` system with zero `sorry`, zero `native_decide`, and only the three standard axioms (`propext`, `Quot.sound`, `Classical.choice`).
   - All **20 advertised theorems**—Theorem 2 (`phiCharge_conserved`, `phiCharge_root_zero`, `base10_p12_selection_rule`), universal conduit soundness (`conduit_soundness`), and 16 infinite-family Lychrel theorems across 15 bases (including both Base-6 families, Base 9, Base 20, Bases $11, 17, 26, 50, 77, 98, 146$, and $2, 4, 8, 16, 32$)—pass `lake comparator --paranoid` across **six independent kernels** (`Lean`, `leanchecker-paranoid`, `lean4lean`, `nanoda`, `con-leche`, and `con-ron`).

**Editorial & Reproducibility Declarations:**
- This manuscript presents original work that has not been published previously and is not under consideration by any other journal.
- The author declares no competing financial or non-financial interests.
- All source code, C/CUDA/Metal engines, Z3 SMT encoders, JSON certificate archives, the zero-dependency Python cross-auditor, and the Lean 4 (`v4.36.0`) formalization are openly available under the MIT License at `https://github.com/tearsofphoenix/lychrel-research` and permanently archived on Zenodo (`DOI: 10.5281/zenodo.25089638`).
- Computational search scripts, C/Python verification harnesses, and Lean 4 formalization boilerplate were developed with modern automated/AI-assisted software engineering tools; every mathematical theorem and proof certificate has been independently verified either by pure-algebraic human-readable proof or by six independent Lean 4 proof-checking kernels with zero trusted external libraries.

Thank you for your time and consideration. I look forward to your editorial assessment.

Sincerely,  
**Isaac Liu**  
Panda Intelligence Software LTD  
Email: `i@pandacat.ai`  
ORCID: `0009-0003-7255-9217`

---

## Suggested Independent Referees

*(None of the researchers below serve on the current *Experimental Mathematics* editorial board, and none have any personal or institutional conflict of interest with the author.)*

1. **Prof. Jeffrey Shallit** — Cheriton School of Computer Science, University of Waterloo, Canada  
   - *Expertise:* Combinatorics on words, finite automata/transducers, automatic sequences, and experimental number theory.
2. **Dr. Jean-Paul Allouche** — CNRS, Institut de Mathématiques de Jussieu–Paris Rive Gauche (IMJ-PRG), Sorbonne Université, France  
   - *Expertise:* Digit-based dynamical maps, automatic sequences, and symbolic dynamics.
3. **Prof. Jeffrey C. Lagarias** — Department of Mathematics, University of Michigan, USA  
   - *Expertise:* Elementary number-theoretic dynamical systems (Collatz / reverse-and-add problems) and experimental number theory.
4. **Prof. Marijn J. H. Heule** — Computer Science Department, Carnegie Mellon University, USA  
   - *Expertise:* SAT/SMT-assisted mathematical proofs, exhaustive computer-assisted refutations, and formally verified certificates.
