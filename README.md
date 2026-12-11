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

4. **Pillar 4 (`theory/` + `colab/base10_conduit_cuda.cu`) — Automated Constructive Lychrel Prover & Base-10 Universal No-Go**
   - `theory/constructive_prover_c.c` + `theory/certify_all_theorems.py`:
     - **O(1)-Branching Outside-In Outer + Middle Unzipper:** Automatically rediscovered all 3 of David Seal's (1996) sporadic bases (**11, 17, 26**) in `< 0.07 s` AND **discovered & symbolically proved 3 brand-new non-power-of-2 Lychrel bases for ALL $n \ge 1$**: **Base 50** ($2\cdot 5^2$, $P=4, L=36, |M|=9$), **Base 77** ($7\cdot 11$ odd composite, $P=6, L=4, |M|=51$), and **Base 98** ($2\cdot 7^2$, $P=4, L=37, |M|=15$) — bringing our certified database (`theory/results/verified_proof_certificates.json`) to **16 formally proved bases** ($2^1..2^{10}, 11, 17, 26, 50, 77, 98$).
     - **Complete 1-Digit Uniform Wire Classification & Base-10 Universal Finite-Tree No-Go Theorem:** Swept ALL **4,194,302** overflow schedules for $p = 2 \dots 22$ in Base 10 (`theory/results/base10_nogo_and_conduits.json`), proving **exact universal finite-tree refutation** (NO growing periodic outer block of ANY length $L \ge 1$ and ANY wire width $k \ge 1$) for **12 periods**: $p \in \{2, 3, 4, 5, 6, 7, 9, 10, 13, 14, 15, 17\}$.
     - **First Two Clean Base-10 Carry-Conduit Outer Blocks Discovered:** `p = 11, L = 29, ovf = 0x470` (`10261416392033952074833150004 · 9^n ... 0^n · 04999512384702603212936141530`, whose `P_full=11, Δ=2` middle-block tree is exhaustively refuted in 3,180 nodes) and `p = 12, L = 53, ovf = 0x888`.

## Quick Reproduction

```bash
# Build local C + Metal GPU engines and Constructive Prover
make -C engine
clang -O3 -pthread theory/constructive_prover_c.c -o theory/constructive_prover_c

# Run Base-10 Universal Finite-Tree No-Go (p=2..22) & Multi-Base Auto-Prover
./theory/constructive_prover_c nogo 10 2 22 80 300000 14
./theory/constructive_prover_c discover 3 100 2 6 40 55 40000 60000 14
python3 theory/certify_all_theorems.py

# Run Pillar 1–3 local pipelines & generate master 4-panel figure
python3 engine/scaling_analysis.py
python3 stats/analyze_196_stats.py
python3 ml/train_lychrel_ml.py
python3 colab/generate_final_figures.py

# Colab CUDA suite (G4 / H100 / A100): open colab/Lychrel_Colab_G4_Pro6000.ipynb
```
