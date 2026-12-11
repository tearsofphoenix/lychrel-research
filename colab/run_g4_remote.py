#!/usr/bin/env python3
"""
Remote orchestration script executed directly on Google Colab G4 (RTX PRO 6000 Blackwell)
via `colab exec -s lychrel-g4 --timeout 0 -f run_g4_remote.py`.
Runs Missions A, B, C, and D with live flushed stdout and saves g4_summary.json.
"""

import json
import os
import random
import subprocess
import sys
import time

WORK_DIR = "/content/lychrel_g4"
os.makedirs(WORK_DIR, exist_ok=True)
os.chdir(WORK_DIR)

SUMMARY = {"start_time": time.strftime("%Y-%m-%d %H:%M:%S"), "sections": {}}


def run_cmd(cmd, label, check=True):
    print(f"\n{'='*72}\n[RUN] {label}\n$ {cmd}\n{'='*72}", flush=True)
    t0 = time.time()
    p = subprocess.Popen(
        cmd, shell=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1
    )
    lines = []
    for line in p.stdout:
        sys.stdout.write(line)
        sys.stdout.flush()
        lines.append(line)
    rc = p.wait()
    dt = time.time() - t0
    out = "".join(lines)
    SUMMARY["sections"][label] = {"cmd": cmd, "rc": rc, "elapsed_s": round(dt, 3), "output": out}
    print(f"[DONE] {label} (rc={rc}, {dt:.2f}s)", flush=True)
    if check and rc != 0:
        raise RuntimeError(f"Command failed ({rc}): {cmd}")
    return out


def detect_nvcc_arch():
    probe_cu = "/tmp/_arch_probe.cu"
    probe_bin = "/tmp/_arch_probe"
    with open(probe_cu, "w") as f:
        f.write("__global__ void k(){} int main(){ k<<<1,1>>>(); return cudaDeviceSynchronize() != cudaSuccess; }\n")
    for flag in [
        "-arch=native",
        "-gencode arch=compute_120,code=sm_120",
        "-gencode arch=compute_100,code=compute_100",
        "-gencode arch=compute_90,code=compute_90",
        "-gencode arch=compute_89,code=compute_89",
        "-gencode arch=compute_80,code=compute_80",
    ]:
        r = subprocess.run(f"nvcc -O3 {flag} {probe_cu} -o {probe_bin}", shell=True, capture_output=True, text=True)
        if r.returncode == 0 and subprocess.run(probe_bin, shell=True).returncode == 0:
            print(f"[ARCH] Selected NVCC flag: {flag}", flush=True)
            return flag
    raise RuntimeError("No working nvcc arch flag found!")


# Step 1: Hardware & Compiler Check
run_cmd("nvidia-smi --query-gpu=name,memory.total,compute_cap,driver_version --format=csv", "gpu_info")
run_cmd("nvcc --version", "nvcc_version")
NVCC_ARCH = detect_nvcc_arch()
SUMMARY["nvcc_arch"] = NVCC_ARCH

# Compile all 3 CUDA engines
run_cmd(f"nvcc -O3 {NVCC_ARCH} base10_conduit_cuda.cu -o base10_conduit_cuda", "compile_conduit")
run_cmd(f"nvcc -O3 {NVCC_ARCH} lychrel_196_cuda.cu -o lychrel_196_cuda", "compile_196")
run_cmd(f"nvcc -O3 {NVCC_ARCH} lychrel_batch_cuda.cu -o lychrel_batch_cuda", "compile_batch")

# Mission A: Generalized Multi-Overflow Carry-Conduit Search
run_cmd("./base10_conduit_cuda selftest", "mission_a_selftest")
run_cmd("./base10_conduit_cuda sweep_outer 10 2 16 36 200000", "mission_a_base10_p2_16")
run_cmd("./base10_conduit_cuda sweep_outer 10 17 17 36 200000", "mission_a_base10_p17")
for b in [12, 14, 18, 20]:
    run_cmd(f"./base10_conduit_cuda sweep_outer {b} 2 10 32 100000", f"mission_a_base{b}_p2_10")

# Mission B: Single-Seed 196 Engine + 96 GB Huge-Int Benchmarks + 10M-Step Run
out_v = run_cmd("./lychrel_196_cuda verify196 10000", "mission_b_verify196")
assert "hash=24f2e19f69af24d6" in out_v and "final_digits=4159" in out_v, "verify196 hash mismatch!"
print("[VERIFIED] verify196 bit-exact match (4,159 digits, hash=24f2e19f69af24d6)!", flush=True)

run_cmd("./lychrel_196_cuda bench 100 50 1024", "mission_b_bench_100M")
run_cmd("./lychrel_196_cuda bench 500 20 2048", "mission_b_bench_500M")
run_cmd("./lychrel_196_cuda bench 1000 10 2048", "mission_b_bench_1000M")
run_cmd("./lychrel_196_cuda deep196 10000000 ckpt_196.bin 2000000", "mission_b_deep196_10M")

# Mission C: Massive Batch Delayed-Palindrome Scanner
out_b = run_cmd("./lychrel_batch_cuda 1 1000000 500", "mission_c_verify_1M")
assert "candidates=115965" in out_b and "max_delay=64 (seed=150296)" in out_b, "batch 1M mismatch!"
print("[VERIFIED] batch 1M exact match!", flush=True)
run_cmd("./lychrel_batch_cuda 1 100000000 500", "mission_c_scan_100M")

# Mission D: Blackwell BF16 FoldedConvTransformer (L=5..12 -> OOD L=13..15)
print(f"\n{'='*72}\n[RUN] mission_d_ml_transformer\n{'='*72}", flush=True)
t_ml = time.time()
import numpy as np
import torch
import torch.nn as nn
from torch.utils.data import Dataset, DataLoader
from sklearn.metrics import roc_auc_score

device = torch.device("cuda" if torch.cuda.is_available() else "cpu")
torch.backends.cuda.matmul.allow_tf32 = True
print("PyTorch:", torch.__version__, "| Device:", torch.cuda.get_device_name(0), flush=True)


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
    valid = np.zeros(max_half, dtype=np.float32)
    feats = np.zeros((max_half, 6), dtype=np.float32)
    take = min(h, max_half)
    for i in range(take):
        a = int(s[i])
        b = int(s[L - 1 - i])
        s_ab = a + b
        valid[i] = 1.0
        feats[i, 0] = a / 9.0
        feats[i, 1] = b / 9.0
        feats[i, 2] = (s_ab % 10) / 9.0
        feats[i, 3] = 1.0 if s_ab >= 10 else 0.0
        feats[i, 4] = 1.0 if a == b else 0.0
        feats[i, 5] = abs(a - b) / 9.0
    return feats, valid


def generate_dataset(lengths, per_len, seed=42):
    rng = random.Random(seed)
    X_f, X_v, y = [], [], []
    seen = set()
    for L in lengths:
        lo, hi = 10 ** (L - 1), 10**L - 1
        cnt = 0
        while cnt < per_len:
            n = rng.randint(lo, hi)
            if n in seen:
                continue
            seen.add(n)
            lbl, _ = classify_seed(n, max_iters=300)
            f, v = encode_folded(n, max_half=16)
            X_f.append(f)
            X_v.append(v)
            y.append(lbl)
            cnt += 1
    return np.stack(X_f), np.stack(X_v), np.array(y, dtype=np.float32)


Xf_tr, Xv_tr, y_tr = generate_dataset(range(5, 13), per_len=8000, seed=101)
Xf_va, Xv_va, y_va = generate_dataset(range(5, 13), per_len=1500, seed=202)
Xf_te, Xv_te, y_te = generate_dataset(range(5, 13), per_len=1500, seed=303)
ood_sets = {L: generate_dataset([L], per_len=2000, seed=400 + L) for L in [13, 14, 15]}
print(f"Dataset ready in {time.time()-t_ml:.1f}s | Train={len(y_tr):,} (conv={y_tr.mean():.3f})", flush=True)


class LychrelDS(Dataset):
    def __init__(self, f, v, y):
        self.f = torch.from_numpy(f)
        self.v = torch.from_numpy(v)
        self.y = torch.from_numpy(y)

    def __len__(self):
        return len(self.y)

    def __getitem__(self, idx):
        return self.f[idx], self.v[idx], self.y[idx]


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
            dropout=0.1, activation="gelu", batch_first=True,
        )
        self.enc = nn.TransformerEncoder(enc_layer, num_layers=num_layers, enable_nested_tensor=False)
        self.head = nn.Sequential(
            nn.Linear(d_model * 2, 128), nn.GELU(), nn.Dropout(0.1), nn.Linear(128, 1)
        )

    def forward(self, x, valid):
        h = self.conv(x.transpose(1, 2)).transpose(1, 2) + self.pos[:, : x.size(1)]
        mask = valid < 0.5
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


@torch.no_grad()
def eval_auc(f, v, y):
    model.eval()
    preds = []
    for i in range(0, len(y), 2048):
        bf = torch.from_numpy(f[i : i + 2048]).to(device)
        bv = torch.from_numpy(v[i : i + 2048]).to(device)
        with torch.amp.autocast("cuda", dtype=torch.bfloat16, enabled=torch.cuda.is_available()):
            logits = model(bf, bv)
        preds.append(torch.sigmoid(logits).float().cpu().numpy())
    return float(roc_auc_score(y, np.concatenate(preds)))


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
        print(f"Epoch {ep:2d}/20 | Val AUC = {va_auc:.4f} (best={best_auc:.4f})", flush=True)

model.load_state_dict(torch.load("best_folded_transformer.pt", weights_only=True))
ml_res = {"in_dist_test_auc_L5_12": eval_auc(Xf_te, Xv_te, y_te), "ood_auc": {}, "collapse_alerts": {}}
print(f"In-Dist Test AUC (L=5..12): {ml_res['in_dist_test_auc_L5_12']:.4f}", flush=True)
for L, (f, v, y) in ood_sets.items():
    auc = eval_auc(f, v, y)
    ml_res["ood_auc"][str(L)] = {"auc": auc, "conv_rate": float(y.mean())}
    print(f"OOD Test AUC (L={L:2d}):       {auc:.4f} (conv_rate={y.mean():.3f})", flush=True)

for seed_n, name in [
    (89, "89 (24 steps)"),
    (10911, "10911 (55 steps)"),
    (9008299, "9008299 (96 steps)"),
    (1186060307891929990, "261-step Record"),
]:
    cur = seed_n
    traj = [cur]
    for _ in range(300):
        cur += rev_int(cur)
        traj.append(cur)
        if is_pal(cur):
            break
    pre = traj[-6:-1]
    fs, vs = zip(*(encode_folded(val, max_half=16) for val in pre))
    with torch.no_grad():
        probs = torch.sigmoid(
            model(torch.from_numpy(np.stack(fs)).to(device), torch.from_numpy(np.stack(vs)).to(device))
        ).cpu().numpy()
    p_list = [round(float(p), 3) for p in probs]
    ml_res["collapse_alerts"][name] = {"final_digits": len(str(traj[-1])), "t_minus_5_to_1": p_list}
    print(f"  {name:20s} (final len={len(str(traj[-1])):3d}): P(conv) at t-5..t-1 = {p_list}", flush=True)

SUMMARY["mission_d_ml"] = ml_res
SUMMARY["end_time"] = time.strftime("%Y-%m-%d %H:%M:%S")
with open(os.path.join(WORK_DIR, "g4_summary.json"), "w") as f:
    json.dump(SUMMARY, f, indent=2)
print("\n[ALL MISSIONS COMPLETE] Saved /content/lychrel_g4/g4_summary.json", flush=True)
