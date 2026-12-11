# Lychrel Problem (196-Algorithm) — Multi-Pillar AI, GPU & Formal Proof Research Suite

A rigorous, reproducible four-pillar investigation of the Lychrel problem ($T_b(x) = x + \operatorname{rev}_b(x)$) spanning Apple Silicon (M4 Pro CPU + Metal GPU + PyTorch MPS) and NVIDIA Data-Center CUDA (Colab A100-SXM4-40GB / H100 / RTX PRO 6000 G4):

1. **Pillar 1 (`engine/` + `colab/`) — Multi-Platform GPU Big-Integer Engines & $O(N^2)$ Scaling**
   - `engine/lychrel_engine.c`: Base-$10^9$ C BigInt engine (`5.04–5.46 Gdig/s` single-core), bit-exact against Python (`FNV1a = 24f2e19f69af24d6` at 10,000 steps of `196`).
   - `engine/lychrel_metal.metal` + `engine/lychrel_metal_host.mm`: Native Apple Silicon Metal GPU shaders (`39.63 Gdig/s` at 500M digits; $[1, 10^7]$ scan in `5.03 s`).
   - `colab/lychrel_196_cuda.cu` (v2 Zero-Host-Sync Device-Driven CUDA Engine): Decoupled 3-phase Base-$10^9$ engine with 256-thread shared-memory carry prefix scan, device-driven async batching (up to 512 steps/sync), atomic palindrome guard, and live checkpoint $\chi^2$ telemetry. Verified on NVIDIA A100-SXM4-40GB up to **217.73 Gdig/s** (500M digits) and **166.19 Gdig/s** (1 Billion digits).
   - `colab/lychrel_batch_cuda.cu`: Massive parallel range scanner — scanned **$[1, 10^9]$ (1 BILLION integers, 500 steps)** in **`58.895 s`** (`16.98 Mseeds/s`), identifying **383,840,235 candidates (`38.3840%`)** and max delay **98** (`143966090`).
   - `engine/scaling_analysis.py`: Exact $O(N^2)$ scaling roadmap toward $10^9$ and $10^{12}$ steps.

2. **Pillar 2 (`stats/`) — Statistical & Dynamical Analysis of `196` (Up to 10M Steps)**
   - `stats/analyze_196_stats.py` & `stats/prove_bulk_asymmetry.py`: Proves persistent **bulk non-uniformity** ($\chi^2 = 206.0, p < 10^{-38}$; $P(0)=P(9)=0.1038$, exact $d \leftrightarrow 9-d$ involution symmetry, `0.99752` cosine match with zero-boundary bulk simulator), exponential boundary layer ($\xi_{\text{MSB}} \approx 3.10, \xi_{\text{LSB}} \approx 5.36$), **Expanding vs. Non-Expanding Mirror-Symmetry Dichotomy** (`0.4981` vs `0.1138`, 0/2,159,626 exceptions), and Markov Borel-Cantelli tail bound ($\le 10^{-62,709}$ after $10^6$ steps).

3. **Pillar 3 (`ml/` + `colab/`) — ML Convergence Probability Prediction & Zero-Shot 119-Digit Collapse Alert**
   - `ml/train_lychrel_ml.py` & `colab/Lychrel_Colab_G4_Pro6000.ipynb`: Step-1 orbit-deduplicated dataset ($L=5..12$, 64k samples on A100 BF16 `FoldedConvTransformer`), achieving **`0.8003` ROC-AUC** in-distribution and **100% zero-shot `1.000` collapse alerts** one step before palindrome formation up to the **119-digit, 261-step world record `1186060307891929990`** (10× longer than training!).

4. **Pillar 4 (`theory/` + `colab/base10_conduit_cuda.cu`) — Exact DFA/SCC Prover, 19 Formally Proved Bases & Base-10 Exception-Free No-Go**
   - `theory/dfa_scc_prover.c` + `theory/dfa_full_prover.c` + `theory/constructive_prover_c.c` + `theory/certify_all_theorems.py`:
     - **Exact DFA-Outer + Depth-Free Markovian Middle Prover:** Automatically rediscovered all 3 of David Seal's (1996) sporadic bases (**11, 17, 26**) in `< 0.07 s` AND **discovered & symbolically proved 6 brand-new non-power-of-2 Lychrel bases for ALL $n \ge 1$**: **Base 9** ($3^2$, **smaller than Base 10, $\Delta=2$**, $P=10, L=46, |M|=7$), **Base 20** ($2^2\cdot 5$, $P=8, L=91, |M|=27$), **Base 50** ($2\cdot 5^2$, $P=4, L=36, |M|=9$), **Base 77** ($7\cdot 11$ odd composite, $P=6, L=4, |M|=51$), **Base 98** ($2\cdot 7^2$, $P=4, L=37, |M|=15$), and **Base 146** ($2\cdot 73$, $P=4, L=80, |M|=7$) — bringing our certified database (`theory/results/verified_proof_certificates.json`) to **19 formally proved bases** ($2^1..2^{10}, 9, 11, 17, 20, 26, 50, 77, 98, 146$).
     - **Exact DFA/SCC Base-10 No-Go & Multi-Digit Wire Classification ($p = 2 \dots 22$, all 4,194,302 overflow schedules):** (`theory/results/base10_nogo_and_conduits.json`) Proves **100% exact finite-DAG refutation** (NO growing periodic outer block of ANY $L \ge 1$ and ANY wire width $k \ge 1$) for **15 periods**: $p \in \{2, 3, 4, 5, 6, 7, 9, 10, 13, 14, 15, 17, 18, 19, 20\}$. Exactly classifies `p = 8, ovf = 0xaa` (`244,785` states, 0 1-digit wires, exact girth $k_{\min} = 20$ with two 20-cycles + 1,104-node SFT of girth $48$ and $\lambda_{\max}=1.0533$), establishing an **exception-free Base-10 no-go for ALL $p \le 10$ and ALL wire widths $1 \le k \le 19$** (plus consecutive $p = 2 \dots 13$ finite-DAG refutation for Base 12).
     - **First Clean Base-10 1-Digit & Multi-Digit Carry Conduits Discovered:** `p = 11, L = 29, ovf = 0x470` (`9^n ... 0^n`, `P_full=11 Δ=2` exhaustively refuted in 3,180 nodes; `P_full=22 Δ=4` checked to 2M states), `p = 12, L = 53, ovf = 0x888` (3 `9/0` self-loops checked to 2M states each at `P_full=24 Δ=3` + 1 verified 9-digit periodic wire `U=482540568, V=585505518`), and `p = 8, ovf = 0xaa` ($k=20, 48$ wires).

## Quick Reproduction

```bash
# Build local C + Metal GPU engines and Exact DFA/SCC Constructive Provers
make -C engine
clang -O3 -pthread theory/dfa_scc_prover.c -o theory/dfa_scc_prover
clang -O3 -pthread theory/dfa_full_prover.c -o theory/dfa_full_prover
clang -O3 -pthread theory/constructive_prover_c.c -o theory/constructive_prover_c

# Run Base-10 Exact DFA/SCC Sweep (p=2..22), p=8 Girth/Entropy Inspection & Base 9/20/146 Auto-Proofs
./theory/dfa_scc_prover sweep 10 2 22 500000 14
./theory/dfa_scc_prover inspect 10 8 aa 2000000
./theory/dfa_full_prover discover_base 9 2 10 14 100000 50 50000 14
./theory/dfa_full_prover discover_base 20 2 10 12 100000 50 100000 14
python3 theory/certify_all_theorems.py

# Run Pillar 1–3 local pipelines & generate master 4-panel figure
python3 engine/scaling_analysis.py
python3 stats/analyze_196_stats.py
python3 ml/train_lychrel_ml.py
python3 colab/generate_final_figures.py

# Colab CUDA suite (G4 / H100 / A100): open colab/Lychrel_Colab_G4_Pro6000.ipynb
```
