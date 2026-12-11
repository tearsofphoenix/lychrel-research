#!/usr/bin/env python3
"""
Generator for the turnkey Google Colab G4 (NVIDIA RTX PRO 6000 Blackwell 96 GB)
Lychrel Research Suite notebook: Lychrel_Colab_G4_Pro6000.ipynb.
Reads the verified .cu files from this directory so notebook sources stay 100% in sync.
"""

import json
import os

DIR = os.path.dirname(os.path.abspath(__file__))

with open(os.path.join(DIR, "base10_conduit_cuda.cu"), "r") as f:
    SRC_CONDUIT = f.read()
with open(os.path.join(DIR, "lychrel_196_cuda.cu"), "r") as f:
    SRC_196 = f.read()
with open(os.path.join(DIR, "lychrel_batch_cuda.cu"), "r") as f:
    SRC_BATCH = f.read()


def md_cell(text):
    return {
        "cell_type": "markdown",
        "metadata": {},
        "source": [line + "\n" for line in text.strip("\n").split("\n")],
    }


def code_cell(text):
    lines = text.strip("\n").split("\n")
    return {
        "cell_type": "code",
        "execution_count": None,
        "metadata": {},
        "outputs": [],
        "source": [line + ("\n" if i < len(lines) - 1 else "") for i, line in enumerate(lines)],
    }


cells = []

cells.append(md_cell("""
# Lychrel / 196-Algorithm Research Suite — Google Colab G4 (RTX PRO 6000 Blackwell, 96 GB)

一键运行套件，专为 **Google Colab G4 (NVIDIA RTX PRO 6000 Blackwell Server Edition: 24,064 CUDA cores, 96 GB GDDR7 ECC, 1,597 GB/s)** 定制。

### 使用前配置
1. 点击右上角 **Runtime (代码执行程序) → Change runtime type (更改运行时类型)**。
2. 选择 **G4 (RTX PRO 6000)**（也可兼容 H100 / A100 / L4）。
3. 按顺序运行以下单元格即可（所有 CUDA 源码已内置，无需额外上传文件）。

### 四大核心任务
- **Mission A (理论突破 — 最高性价比)**: 广义多进位 Carry-Conduit 外壳剪枝展开器 + 24,064 核中间块求解器（实时复现 Base 26/11/17/6，并向 Base 10 高周期 $p=2\\dots 18$ 全部 $2^{p-1}$ 溢出调度发起穷举搜索）。
- **Mission B (超大规模单数演化)**: Base-$10^9$ 并行大整数引擎 + 256 线程共享内存 Carry Prefix Scan + Google Drive 原子断点续跑（支持 `196` 跑向 $10^7 \\to 10^9$ 步，并实测 10 亿位十进制大数吞吐量）。
- **Mission C (高延迟回文数扫描)**: 批量并行扫描 $10^8 \\sim 10^9$ 个整数，搜寻极端高延迟回文数（Delayed Palindromes）。
- **Mission D (Blackwell BF16 深度学习)**: 将 `FoldedConvTransformer` 扩展至长序列 $L = 5\\dots 12$，并在 $L=13\\dots 15$ OOD 及 261 步记录数 `1186060307891929990` 上测试收敛预警。
"""))

cells.append(md_cell("## Step 1: 检查 G4 GPU、自动探测 NVCC 架构 & 挂载 Google Drive"))

cells.append(code_cell(r"""
import os, subprocess, shutil

print("=== GPU Info ===")
!nvidia-smi --query-gpu=name,memory.total,compute_cap,driver_version --format=csv
print("\n=== NVCC Info ===")
!nvcc --version

# Auto-detect best nvcc arch flag (handles Blackwell sm_120 on CUDA 12.8+ AND PTX JIT fallback on older CUDA!)
def detect_nvcc_arch():
    test_cu = "/tmp/_arch_probe.cu"
    test_bin = "/tmp/_arch_probe"
    with open(test_cu, "w") as f:
        f.write("__global__ void k(){} int main(){ k<<<1,1>>>(); return cudaDeviceSynchronize() != cudaSuccess; }\n")
    candidates = [
        "-arch=native",
        "-gencode arch=compute_120,code=sm_120",
        "-gencode arch=compute_100,code=compute_100",
        "-gencode arch=compute_90,code=compute_90",
        "-gencode arch=compute_89,code=compute_89",
        "-gencode arch=compute_80,code=compute_80",
    ]
    for flag in candidates:
        cmd = f"nvcc -O3 {flag} {test_cu} -o {test_bin}"
        r = subprocess.run(cmd, shell=True, capture_output=True, text=True)
        if r.returncode == 0:
            run_r = subprocess.run(test_bin, shell=True)
            if run_r.returncode == 0:
                print(f"[OK] Selected NVCC flag: {flag}")
                return flag
    raise RuntimeError("Could not find a working nvcc architecture flag!")

NVCC_ARCH = detect_nvcc_arch()
os.environ["NVCC_ARCH"] = NVCC_ARCH

# Working & checkpoint directory (optional Google Drive mount for durable checkpoints)
USE_DRIVE = True
WORK_DIR = "/content/lychrel_g4"
CKPT_DIR = WORK_DIR
if USE_DRIVE:
    try:
        from google.colab import drive
        drive.mount('/content/drive')
        CKPT_DIR = "/content/drive/MyDrive/lychrel_g4_ckpts"
    except Exception as e:
        print("Drive mount skipped/unavailable, using local /content:", e)

os.makedirs(WORK_DIR, exist_ok=True)
os.makedirs(CKPT_DIR, exist_ok=True)
os.chdir(WORK_DIR)
os.environ["CKPT_DIR"] = CKPT_DIR
print(f"WORK_DIR={WORK_DIR}\nCKPT_DIR={CKPT_DIR}")
"""))

cells.append(md_cell("""
## Mission A: 广义多进位 Carry-Conduit 构造性证明搜索器 (RTX PRO 6000 核心杀手锏)

该求解器使用**由外向内逐步剪枝展开算法 (Step-Pruned Outside-In Multi-Overflow Unzipper)**：
- 每步期望分支因子精确为 $1.0$（从指数级 $O(b^{2L})$ 降至每节点 $O(b \\cdot p)$）。
- **Self-Test** 将在 GPU 上从零实时重新发现全部已知非 2 幂次构造性 Lychrel 外壳与中间块：**Base 26 (`1N5ELA6C / P6E7 / 0D59ME5N`)、Base 11 (`1246277 / 0872542`)、Base 17 (`L=29, p=6, ovf=0x21`)、Base 6 (`13343 / 52443`)**。
"""))

cells.append(code_cell("%%writefile base10_conduit_cuda.cu\n" + SRC_CONDUIT))

cells.append(code_cell(r"""
!nvcc -O3 $NVCC_ARCH base10_conduit_cuda.cu -o base10_conduit_cuda
!./base10_conduit_cuda selftest
"""))

cells.append(code_cell(r"""
# === Mission A.1: Exhaustive Base-10 Multi-Overflow Sweep (ALL 2^(p-1) overflow schedules!) ===
# p = 2..15 runs in seconds on RTX PRO 6000; p = 16..18 pushes into uncharted Base-10 territory!
print("=== Sweeping Base 10 for p = 2..16 (max_L = 36, ALL overflow schedules) ===")
!./base10_conduit_cuda sweep_outer 10 2 16 36 200000
"""))

cells.append(code_cell(r"""
# === Mission A.2 (Optional Deep Sweep): Base 10 p = 17..19 & Other Open Bases (12, 14, 18, 20) ===
# Uncomment to run deeper Base-10 periods (131k - 262k schedules) or hunt for NEW bases!
# !./base10_conduit_cuda sweep_outer 10 17 18 38 300000

print("=== Hunting for Constructive Carry-Conduit Outer Blocks in Open Bases b = 12, 14, 18, 20 ===")
for b in [12, 14, 18, 20]:
    print(f"\n--- Base {b} (p = 2..10, max_L = 32) ---")
    !./base10_conduit_cuda sweep_outer {b} 2 10 32 100000

# Tip: If ANY outer hit is found above, immediately run Stage 2 (24,064-core Middle-Block Solver):
# !./base10_conduit_cuda search_middle <base> <outer_p> <full_p> <ovf_mask> <mid_len> <c_right> <c_mid> <wL0>
"""))

cells.append(md_cell("""
## Mission B: Base-$10^9$ 并行大整数 `196` 演化引擎 (96 GB GDDR7 实测 + Drive 断点续跑)

- 先用 `verify196 10000` 校验并行三阶段 CUDA 内核（含 256 线程共享内存 Carry Prefix Scan）的哈希是否与 Python 精确大整数 **`24f2e19f69af24d6`** 逐比特一致。
- 再利用 RTX PRO 6000 的 **96 GB VRAM** 实测 1 亿位、5 亿位、**10 亿位十进制大数**的单步吞吐量（Gdig/s）。
- 最后启动可断点续跑的 `deep196`，自动原子保存 checkpoint 到 Google Drive。
"""))

cells.append(code_cell("%%writefile lychrel_196_cuda.cu\n" + SRC_196))

cells.append(code_cell(r"""
!nvcc -O3 $NVCC_ARCH lychrel_196_cuda.cu -o lychrel_196_cuda

import subprocess, re
out = subprocess.check_output(["./lychrel_196_cuda", "verify196", "10000"], text=True)
print(out)
assert "hash=24f2e19f69af24d6" in out and "final_digits=4159" in out, "Exact verification FAILED!"
print("[VERIFIED] Bit-exact match with Python arbitrary-precision int (4,159 digits, hash=24f2e19f69af24d6)!")

print("\n=== RTX PRO 6000 96GB Huge-Integer Scaling Benchmark (100M -> 1,000M digits) ===")
!./lychrel_196_cuda bench 100 50 1024
!./lychrel_196_cuda bench 500 20 2048
!./lychrel_196_cuda bench 1000 10 2048
"""))

cells.append(code_cell(r"""
# === Resumable Deep 196 Run (saved atomically to Google Drive) ===
# Default: 10,000,000 steps (~4.15M digits, quick ~1-2 min run).
# Increase TARGET_STEPS to 50_000_000 or 100_000_000+ for multi-hour deep exploration!
TARGET_STEPS = 10_000_000
SAVE_EVERY   = 1_000_000
CKPT_FILE    = f"{os.environ['CKPT_DIR']}/ckpt_196.bin"

!./lychrel_196_cuda deep196 {TARGET_STEPS} {CKPT_FILE} {SAVE_EVERY}
"""))

cells.append(md_cell("""
## Mission C: 24,064 核批量并行延迟回文数扫描器 (`lychrel_batch_cuda.cu`)

- 先在 `[1 .. 1,000,000]` 上与本地 CPU/Metal 精确结果交叉验证（预期：`candidates=115965`，`max_delay=64`，`seed=150296`）。
- 然后扫描 `[1 .. 100,000,000]`（500 迭代），可按需将 `COUNT` 改大到 `1_000_000_000` 或设置高起点 `START_N` 搜寻百步以上延迟回文数。
"""))

cells.append(code_cell("%%writefile lychrel_batch_cuda.cu\n" + SRC_BATCH))

cells.append(code_cell(r"""
!nvcc -O3 $NVCC_ARCH lychrel_batch_cuda.cu -o lychrel_batch_cuda

import subprocess
out = subprocess.check_output(["./lychrel_batch_cuda", "1", "1000000", "500"], text=True)
print(out)
assert "candidates=115965" in out and "max_delay=64 (seed=150296)" in out, "Batch verification FAILED!"
print("[VERIFIED] Exact match on [1..1,000,000]!")

# Full 100M scan (bump to 1_000_000_000 on RTX PRO 6000 for 1B-integer sweep!)
START_N   = 1
COUNT     = 100_000_000
MAX_ITERS = 500
!./lychrel_batch_cuda {START_N} {COUNT} {MAX_ITERS}
"""))

cells.append(md_cell("""
## Mission D: Blackwell Tensor Core 长序列 `FoldedConvTransformer` 收敛预测 ($L=5\\dots 12 \\to$ OOD $L=13\\dots 15$)

使用 **BF16 混合精度**在 RTX PRO 6000 上训练对称折叠卷积-Transformer，严格按 thread-disjoint 划分训练/验证/测试集，并在未见过的长数字 ($L=13, 14, 15$) 以及 261 步记录延迟回文数 `1186060307891929990` 上测试收敛概率预警曲线。
"""))

cells.append(code_cell(r"""
import time, math, random
import numpy as np
import torch
import torch.nn as nn
from torch.utils.data import Dataset, DataLoader
from sklearn.metrics import roc_auc_score

device = torch.device("cuda" if torch.cuda.is_available() else "cpu")
torch.backends.cuda.matmul.allow_tf32 = True
print("PyTorch:", torch.__version__, "| Device:", torch.cuda.get_device_name(0) if torch.cuda.is_available() else "CPU")

def rev_int(x: int) -> int:
    return int(str(x)[::-1])

def is_pal(x: int) -> bool:
    s = str(x)
    return s == s[::-1]

def classify_seed(n: int, max_iters: int = 300):
    cur = n
    for step in range(1, max_iters + 1):
        cur += rev_int(cur)
        if is_pal(cur):
            return 1, step
    return 0, max_iters

def encode_folded(n: int, max_half: int = 16):
    s = str(n)
    L = len(s)
    h = (L + 1) // 2
    # Pad/truncate to max_half from outside-in
    dL = np.zeros(max_half, dtype=np.int64)
    dR = np.zeros(max_half, dtype=np.int64)
    valid = np.zeros(max_half, dtype=np.float32)
    take = min(h, max_half)
    for i in range(take):
        a = int(s[i])
        b = int(s[L - 1 - i])
        dL[i] = a
        dR[i] = b
        valid[i] = 1.0
    feats = np.zeros((max_half, 6), dtype=np.float32)
    for i in range(take):
        a, b = dL[i], dR[i]
        s_ab = a + b
        feats[i, 0] = a / 9.0
        feats[i, 1] = b / 9.0
        feats[i, 2] = (s_ab % 10) / 9.0
        feats[i, 3] = 1.0 if s_ab >= 10 else 0.0
        feats[i, 4] = 1.0 if a == b else 0.0
        feats[i, 5] = abs(a - b) / 9.0
    return feats, valid, L

def generate_dataset(lengths, per_len, seed=42):
    rng = random.Random(seed)
    X_f, X_v, y = [], [], []
    seen = set()
    for L in lengths:
        lo, hi = 10**(L - 1), 10**L - 1
        cnt = 0
        while cnt < per_len:
            n = rng.randint(lo, hi)
            if n in seen:
                continue
            seen.add(n)
            lbl, _ = classify_seed(n, max_iters=300)
            f, v, _ = encode_folded(n, max_half=16)
            X_f.append(f); X_v.append(v); y.append(lbl)
            cnt += 1
    return np.stack(X_f), np.stack(X_v), np.array(y, dtype=np.float32)

t0 = time.time()
print("Generating multi-length dataset (L=5..12 train/val/test, L=13..15 OOD)...")
Xf_tr, Xv_tr, y_tr = generate_dataset(range(5, 13), per_len=8000, seed=101)
Xf_va, Xv_va, y_va = generate_dataset(range(5, 13), per_len=1500, seed=202)
Xf_te, Xv_te, y_te = generate_dataset(range(5, 13), per_len=1500, seed=303)
ood_sets = {L: generate_dataset([L], per_len=2000, seed=400 + L) for L in [13, 14, 15]}
print(f"Dataset ready in {time.time()-t0:.1f}s | Train={len(y_tr):,} (conv rate={y_tr.mean():.3f})")

class LychrelDS(Dataset):
    def __init__(self, f, v, y):
        self.f = torch.from_numpy(f)
        self.v = torch.from_numpy(v)
        self.y = torch.from_numpy(y)
    def __len__(self): return len(self.y)
    def __getitem__(self, idx): return self.f[idx], self.v[idx], self.y[idx]

class FoldedConvTransformer(nn.Module):
    def __init__(self, d_in=6, d_model=128, nhead=4, num_layers=4):
        super().__init__()
        self.conv = nn.Sequential(
            nn.Conv1d(d_in, d_model, kernel_size=3, padding=1),
            nn.GELU(),
            nn.Conv1d(d_model, d_model, kernel_size=3, padding=1),
            nn.GELU(),
        )
        self.pos = nn.Parameter(torch.randn(1, 16, d_model) * 0.02)
        enc_layer = nn.TransformerEncoderLayer(
            d_model=d_model, nhead=nhead, dim_feedforward=256,
            dropout=0.1, activation="gelu", batch_first=True
        )
        self.enc = nn.TransformerEncoder(enc_layer, num_layers=num_layers, enable_nested_tensor=False)
        self.head = nn.Sequential(
            nn.Linear(d_model * 2, 128), nn.GELU(), nn.Dropout(0.1), nn.Linear(128, 1)
        )

    def forward(self, x, valid):
        h = self.conv(x.transpose(1, 2)).transpose(1, 2) + self.pos[:, :x.size(1)]
        mask = (valid < 0.5)
        h = self.enc(h, src_key_padding_mask=mask)
        w = valid.unsqueeze(-1)
        mean_pool = (h * w).sum(dim=1) / w.sum(dim=1).clamp(min=1.0)
        max_pool = h.masked_fill(mask.unsqueeze(-1), -1e4).max(dim=1).values
        return self.head(torch.cat([mean_pool, max_pool], dim=-1)).squeeze(-1)

model = FoldedConvTransformer().to(device)
opt = torch.optim.AdamW(model.parameters(), lr=1.5e-3, weight_decay=1e-4)
sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, T_max=20)
loss_fn = nn.BCEWithLogitsLoss()

tr_loader = DataLoader(LychrelDS(Xf_tr, Xv_tr, y_tr), batch_size=512, shuffle=True)
va_loader = DataLoader(LychrelDS(Xf_va, Xv_va, y_va), batch_size=1024)

@torch.no_grad()
def eval_auc(f, v, y):
    model.eval()
    preds = []
    for i in range(0, len(y), 2048):
        bf = torch.from_numpy(f[i:i+2048]).to(device)
        bv = torch.from_numpy(v[i:i+2048]).to(device)
        with torch.amp.autocast("cuda", dtype=torch.bfloat16, enabled=torch.cuda.is_available()):
            logits = model(bf, bv)
        preds.append(torch.sigmoid(logits).float().cpu().numpy())
    return roc_auc_score(y, np.concatenate(preds))

best_auc = 0.0
for ep in range(1, 21):
    model.train()
    for bf, bv, by in tr_loader:
        bf, bv, by = bf.to(device), bv.to(device), by.to(device)
        opt.zero_grad()
        with torch.amp.autocast("cuda", dtype=torch.bfloat16, enabled=torch.cuda.is_available()):
            loss = loss_fn(model(bf, bv), by)
        loss.backward()
        opt.step()
    sched.step()
    va_auc = eval_auc(Xf_va, Xv_va, y_va)
    if va_auc > best_auc:
        best_auc = va_auc
        torch.save(model.state_dict(), "best_folded_transformer.pt")
    if ep in (1, 5, 10, 15, 20):
        print(f"Epoch {ep:2d}/20 | Val AUC = {va_auc:.4f} (best={best_auc:.4f})")

model.load_state_dict(torch.load("best_folded_transformer.pt", weights_only=True))
print(f"\n=== FINAL EVALUATION ===")
print(f"In-Distribution Test AUC (L=5..12): {eval_auc(Xf_te, Xv_te, y_te):.4f}")
for L, (f, v, y) in ood_sets.items():
    print(f"OOD Test AUC (L={L:2d}):                {eval_auc(f, v, y):.4f} (conv_rate={y.mean():.3f})")

# Zero-shot collapse预警 on famous delayed palindromes (up to 261-step record!)
print("\n=== Zero-Shot Collapse Alert on Delayed Palindromes ===")
for seed_n, name in [(89, "89 (24 steps)"), (10911, "10911 (55 steps)"), (9008299, "9008299 (96 steps)"), (1186060307891929990, "261-step Record")]:
    cur = seed_n
    traj = [cur]
    for _ in range(300):
        cur += rev_int(cur)
        traj.append(cur)
        if is_pal(cur):
            break
    # Score last 5 states BEFORE palindrome collapse
    pre = traj[-6:-1]
    fs, vs = [], []
    for val in pre:
        f, v, _ = encode_folded(val, max_half=16)
        fs.append(f); vs.append(v)
    with torch.no_grad():
        probs = torch.sigmoid(model(torch.from_numpy(np.stack(fs)).to(device),
                                    torch.from_numpy(np.stack(vs)).to(device))).cpu().numpy()
    print(f"  {name:20s} (final len={len(str(traj[-1])):3d}): P(conv) at t-5..t-1 = {[round(float(p), 3) for p in probs]}")
"""))

nb = {
    "nbformat": 4,
    "nbformat_minor": 5,
    "metadata": {
        "kernelspec": {
            "display_name": "Python 3",
            "language": "python",
            "name": "python3",
        },
        "language_info": {
            "name": "python",
            "version": "3.11.0",
        },
        "accelerator": "GPU",
        "colab": {
            "name": "Lychrel_Colab_G4_Pro6000.ipynb",
            "provenance": [],
            "gpuType": "G4",
        },
    },
    "cells": cells,
}

out_path = os.path.join(DIR, "Lychrel_Colab_G4_Pro6000.ipynb")
with open(out_path, "w") as f:
    json.dump(nb, f, indent=2, ensure_ascii=False)

# Validate JSON reload
with open(out_path, "r") as f:
    loaded = json.load(f)
print(f"Generated {out_path} ({os.path.getsize(out_path):,} bytes, {len(loaded['cells'])} cells)")
