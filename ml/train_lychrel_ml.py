#!/usr/bin/env python3
"""
Pillar 3: Machine Learning Prediction of Convergence Probability for Lychrel Digit Sequences.

Rigorous anti-leakage experimental design:
- Thread-disjoint train/val/test split (grouped by step-1 orbit hash so mirror-sum
  equivalent seeds never leak across splits!).
- Out-of-distribution (OOD) length generalization: train on L in {5, 6, 7, 8},
  evaluate on completely unseen lengths L = 9 and L = 10.
- Models compared:
  1) Length-only Baseline (captures pure length prior P(conv | L))
  2) Logistic Regression on 0-step sequence features
  3) HistGradientBoosting (GBDT) on 0-step sequence features (no lookahead!)
  4) HistGradientBoosting (GBDT) on 0-step + 1-step carry-asymmetry features
  5) PyTorch Folded-Sequence 1D-CNN + BiGRU trained on Apple Silicon GPU (MPS)
- Evaluates ROC-AUC, PR-AUC, Brier Score, Permutation Feature Importance, and
  scores intermediate states along 196 vs delayed palindromes (89, 10911, 150296, 9008299).
"""

import json
import math
import time
import random
from typing import List, Tuple, Dict

import numpy as np
from sklearn.metrics import roc_auc_score, average_precision_score, brier_score_loss
from sklearn.linear_model import LogisticRegression
from sklearn.preprocessing import StandardScaler
from sklearn.pipeline import make_pipeline
from sklearn.ensemble import HistGradientBoostingClassifier
from sklearn.inspection import permutation_importance

import torch
import torch.nn as nn
from torch.utils.data import Dataset, DataLoader

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt


OUT_JSON = "/Users/isaac/workspace/AI/lychrel/ml/results/ml_convergence_report.json"
OUT_PNG = "/Users/isaac/workspace/AI/lychrel/ml/results/lychrel_ml_results.png"


def rev_add_int(x: int) -> int:
    return x + int(str(x)[::-1])


def is_pal_int(x: int) -> bool:
    s = str(x)
    return s == s[::-1]


def solve_seed(x: int, max_iters: int = 300) -> Tuple[int, int]:
    """Return (converged_flag 0/1, steps_or_max)."""
    cur = x
    for step in range(1, max_iters + 1):
        cur = cur + int(str(cur)[::-1])
        s = str(cur)
        if s == s[::-1]:
            return 1, step
    return 0, max_iters


def extract_features(x: int) -> Tuple[np.ndarray, np.ndarray]:
    """
    Extract two feature vectors for integer x:
      - feat_0step (15 dims): PURE 0-step properties of x's digit string (ZERO future steps!).
      - feat_plus1 (21 dims): adds 1-step carry-asymmetry & post-step-1 structure.
    Note: Exact 1-step carry sequence c_0..c_{L-1} is a deterministic local property of
    adding x + rev(x), computable in O(L) from x alone.
    """
    s = str(x)
    L = len(s)
    d = [ord(ch) - 48 for ch in s]  # MSB-first: d[0] = MSB, d[L-1] = LSB
    half = L // 2

    # Mirror pairs (from outer to inner): lo = d[L-1-i], hi = d[i]
    pair_sums = [d[i] + d[L - 1 - i] for i in range(half)]
    if L % 2 == 1:
        mid_sum = 2 * d[half]
    else:
        mid_sum = -1

    carry_gen = sum(1 for v in pair_sums if v >= 10)
    prop_nine = sum(1 for v in pair_sums if v == 9)
    small_pair = sum(1 for v in pair_sums if v <= 8)
    mirror_match = sum(1 for i in range(half) if d[i] == d[L - 1 - i])
    diff_pm1 = sum(1 for i in range(half) if (d[i] - d[L - 1 - i]) % 10 in (0, 1, 9))

    # Immediate 0-step exact carry check along x + rev(x) (right to left)
    # Note: c[j] is carry out of position j (from LSB=0 to MSB=L-1)
    carries = [0] * L
    c = 0
    for j in range(L):
        # LSB index j corresponds to d[L-1-j] paired with d[j]
        sm = d[L - 1 - j] + d[j] + c
        if sm >= 10:
            c = 1
        else:
            c = 0
        carries[j] = c
    will_expand = c

    # Carry asymmetry count: for i = 0..half-1, compare incoming carry at pos i (carries[i-1])
    # vs incoming carry at pos L-1-i (carries[L-2-i])!
    carry_asym = 0
    for i in range(half):
        c_lo = carries[i - 1] if i > 0 else 0
        c_hi = carries[L - 2 - i] if (L - 2 - i) >= 0 else 0
        if c_lo != c_hi:
            carry_asym += 1

    # Digit & pair-sum entropies
    dc = np.bincount(d, minlength=10) / float(L)
    d_ent = float(-np.sum(dc[dc > 0] * np.log2(dc[dc > 0])))
    mean_ps = float(np.mean(pair_sums)) if half > 0 else 0.0
    std_ps = float(np.std(pair_sums)) if half > 0 else 0.0
    outer_sum = float(d[0] + d[L - 1])
    inner_sum = float(pair_sums[-1]) if half > 0 else float(mid_sum)
    zero_carry_all = 1.0 if (max(pair_sums, default=0) < 10 and (mid_sum < 10)) else 0.0
    mod9 = float(sum(d) % 9) / 8.0
    # Alternating sum mod 11 (exact divisibility by 11)
    alt = sum(d[i] if i % 2 == 0 else -d[i] for i in range(L)) % 11
    div11 = 1.0 if alt == 0 else 0.0

    # Pure 0-step features (16 dims — all computable directly from digits of x without iterating)
    f0 = np.array([
        float(L),
        float(L % 2),
        carry_gen / max(half, 1),
        prop_nine / max(half, 1),
        small_pair / max(half, 1),
        mirror_match / max(half, 1),
        diff_pm1 / max(half, 1),
        outer_sum / 18.0,
        inner_sum / 18.0,
        mean_ps / 18.0,
        std_ps / 9.0,
        d_ent / math.log2(10),
        zero_carry_all,
        float(will_expand),
        carry_asym / max(half, 1),
        float(carry_asym),
    ], dtype=np.float32)

    # +1-step lookahead features (6 extra dims from T(x))
    x1 = x + int(s[::-1])
    s1 = str(x1)
    L1 = len(s1)
    d1 = [ord(ch) - 48 for ch in s1]
    h1 = L1 // 2
    ps1 = [d1[i] + d1[L1 - 1 - i] for i in range(h1)]
    c1_gen = sum(1 for v in ps1 if v >= 10) / max(h1, 1)
    c1_nine = sum(1 for v in ps1 if v == 9) / max(h1, 1)
    mm1 = sum(1 for i in range(h1) if d1[i] == d1[L1 - 1 - i]) / max(h1, 1)
    # 1-step carry asymmetry on x1
    car1 = [0] * L1
    cc = 0
    for j in range(L1):
        sm = d1[L1 - 1 - j] + d1[j] + cc
        cc = 1 if sm >= 10 else 0
        car1[j] = cc
    ca1 = sum(1 for i in range(h1) if (car1[i - 1] if i > 0 else 0) != (car1[L1 - 2 - i] if (L1 - 2 - i) >= 0 else 0))
    is_pal1 = 1.0 if s1 == s1[::-1] else 0.0

    f1 = np.concatenate([
        f0,
        np.array([
            div11,
            mod9,
            c1_gen,
            c1_nine,
            mm1,
            ca1 / max(h1, 1),
            float(ca1),
            float(cc),
            is_pal1,
        ], dtype=np.float32),
    ])
    return f0, f1


FEAT0_NAMES = [
    "length_L", "is_odd_len", "carry_pair_frac", "nine_pair_frac", "small_pair_frac",
    "mirror_match_frac", "diff_pm1_frac", "outer_sum", "inner_sum", "mean_pair_sum",
    "std_pair_sum", "digit_entropy", "zero_carry_all", "will_expand_step1",
    "carry_asym_frac", "carry_asym_count"
]
FEAT1_NAMES = FEAT0_NAMES + [
    "div11", "mod9", "step1_carry_gen_frac", "step1_nine_frac",
    "step1_mirror_match_frac", "step1_carry_asym_frac", "step1_carry_asym_count",
    "step2_will_expand", "is_pal_step1"
]


def encode_folded_sequence(x: int, max_half: int = 16) -> Tuple[np.ndarray, int]:
    """
    Encode integer x as a folded mirror-pair sequence of shape (max_half, 6):
    For i = 0..half-1 (outer to inner):
      [d_hi/9, d_lo/9, (d_hi+d_lo)/18, I(sum>=10), I(sum==9), I(d_hi==d_lo)]
    If L is odd, include center digit [d_mid/9, d_mid/9, 2*d_mid/18, I(2*d_mid>=10), 0, 1].
    """
    s = str(x)
    L = len(s)
    d = [ord(ch) - 48 for ch in s]
    seq_len = min((L + 1) // 2, max_half)
    arr = np.zeros((max_half, 6), dtype=np.float32)
    for i in range(seq_len):
        hi = d[i]
        lo = d[L - 1 - i]
        sm = hi + lo
        arr[i, 0] = hi / 9.0
        arr[i, 1] = lo / 9.0
        arr[i, 2] = sm / 18.0
        arr[i, 3] = 1.0 if sm >= 10 else 0.0
        arr[i, 4] = 1.0 if sm == 9 else 0.0
        arr[i, 5] = 1.0 if hi == lo else 0.0
    return arr, seq_len


def generate_thread_disjoint_dataset(seed: int = 42):
    """
    Generate unique-orbit dataset across lengths L = 5, 6, 7, 8 (in-dist) and L = 9, 10 (OOD).
    Deduplicates by step-1 value T(x) so no two mirror-sum equivalent integers appear twice!
    """
    rng = random.Random(seed)
    seen_step1 = set()

    def sample_length(L: int, target_n: int):
        lo = 10 ** (L - 1)
        hi = 10 ** L - 1
        xs, y_conv, y_steps, f0s, f1s, seqs, slens = [], [], [], [], [], [], []
        attempts = 0
        while len(xs) < target_n and attempts < target_n * 20:
            attempts += 1
            x = rng.randint(lo, hi)
            if is_pal_int(x):
                continue
            x1 = rev_add_int(x)
            if x1 in seen_step1:
                continue
            seen_step1.add(x1)
            conv, st = solve_seed(x, max_iters=300)
            f0, f1 = extract_features(x)
            sq, sl = encode_folded_sequence(x, max_half=16)
            xs.append(x)
            y_conv.append(conv)
            y_steps.append(st)
            f0s.append(f0)
            f1s.append(f1)
            seqs.append(sq)
            slens.append(sl)
        return {
            "x": np.array(xs, dtype=np.int64),
            "y": np.array(y_conv, dtype=np.int64),
            "steps": np.array(y_steps, dtype=np.int64),
            "f0": np.stack(f0s),
            "f1": np.stack(f1s),
            "seq": np.stack(seqs),
            "slen": np.array(slens, dtype=np.int64),
        }

    print("Generating thread-disjoint dataset across L = 5..10...")
    by_len = {}
    counts = {5: 8000, 6: 10000, 7: 10000, 8: 10000, 9: 5000, 10: 5000}
    for L, n in counts.items():
        d = sample_length(L, n)
        conv_rate = float(np.mean(d["y"]))
        print(f"  L={L:2d}: n={len(d['y']):5d} unique step-1 orbits | converge_rate={conv_rate:.4f} | lychrel_cand_rate={1-conv_rate:.4f}")
        by_len[L] = d
    return by_len


class FoldedSeqDataset(Dataset):
    def __init__(self, seq, slen, lengths, y):
        self.seq = torch.from_numpy(seq)
        self.slen = torch.from_numpy(slen)
        self.lengths = torch.from_numpy(lengths.astype(np.float32))
        self.y = torch.from_numpy(y.astype(np.float32))

    def __len__(self):
        return len(self.y)

    def __getitem__(self, idx):
        return self.seq[idx], self.slen[idx], self.lengths[idx], self.y[idx]


class FoldedConvTransformer(nn.Module):
    """
    Length-generalizable Folded-Sequence Neural Architecture (Apple Silicon MPS native):
    Takes folded mirror-pair sequence (outer -> inner) with Multi-Scale 1D Residual Conv
    (capturing local carry propagation) + 2-Layer Transformer Encoder (capturing long-range
    symmetric carry interactions) + masked mean/max pooling + length features.
    """
    def __init__(self, in_dim: int = 6, hid: int = 64, max_half: int = 16):
        super().__init__()
        self.in_proj = nn.Linear(in_dim, hid)
        self.pos_emb = nn.Parameter(torch.randn(1, max_half, hid) * 0.02)
        self.conv1 = nn.Conv1d(hid, hid, kernel_size=3, padding=1)
        self.conv2 = nn.Conv1d(hid, hid, kernel_size=3, padding=2, dilation=2)
        self.norm1 = nn.LayerNorm(hid)
        enc_layer = nn.TransformerEncoderLayer(
            d_model=hid, nhead=4, dim_feedforward=hid * 2,
            dropout=0.1, activation="gelu", batch_first=True
        )
        self.encoder = nn.TransformerEncoder(enc_layer, num_layers=2, enable_nested_tensor=False)
        self.head = nn.Sequential(
            nn.Linear(hid * 2 + 2, 128),
            nn.GELU(),
            nn.Dropout(0.15),
            nn.Linear(128, 64),
            nn.GELU(),
            nn.Linear(64, 1),
        )

    def forward(self, x, slen, L_scalar):
        # x: (B, T, 6)
        B, T, _ = x.shape
        h = self.in_proj(x) + self.pos_emb[:, :T, :]
        c = torch.nn.functional.gelu(self.conv1(h.transpose(1, 2)))
        c = torch.nn.functional.gelu(self.conv2(c)).transpose(1, 2)
        h = self.norm1(h + c)

        ar = torch.arange(T, device=x.device).unsqueeze(0)  # (1, T)
        valid_mask = ar < slen.unsqueeze(1)                 # (B, T)
        out = self.encoder(h, src_key_padding_mask=~valid_mask)

        mask_f = valid_mask.unsqueeze(-1).float()
        mean_pool = (out * mask_f).sum(dim=1) / mask_f.sum(dim=1).clamp(min=1.0)
        max_pool = out.masked_fill(~valid_mask.unsqueeze(-1), -1e9).max(dim=1).values

        len_feat = torch.stack([L_scalar / 10.0, (L_scalar % 2)], dim=1)
        feat = torch.cat([mean_pool, max_pool, len_feat], dim=1)
        return self.head(feat).squeeze(-1)


def train_pytorch_model(train_d, val_d, device):
    model = FoldedConvTransformer(in_dim=6, hid=64, max_half=16).to(device)
    opt = torch.optim.AdamW(model.parameters(), lr=2.0e-3, weight_decay=1e-4)
    epochs = 24
    sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, T_max=epochs)
    loss_fn = nn.BCEWithLogitsLoss()

    tr_ds = FoldedSeqDataset(train_d["seq"], train_d["slen"], train_d["f0"][:, 0], train_d["y"])
    va_ds = FoldedSeqDataset(val_d["seq"], val_d["slen"], val_d["f0"][:, 0], val_d["y"])
    tr_dl = DataLoader(tr_ds, batch_size=256, shuffle=True)
    va_dl = DataLoader(va_ds, batch_size=512, shuffle=False)

    best_auc = -1.0
    best_state = None
    t0 = time.time()
    for ep in range(1, epochs + 1):
        model.train()
        for sq, sl, ls, y in tr_dl:
            sq, sl, ls, y = sq.to(device), sl.to(device), ls.to(device), y.to(device)
            opt.zero_grad()
            logits = model(sq, sl, ls)
            loss = loss_fn(logits, y)
            loss.backward()
            opt.step()
        sched.step()

        # Validation AUC
        model.eval()
        preds, ys = [], []
        with torch.no_grad():
            for sq, sl, ls, y in va_dl:
                p = torch.sigmoid(model(sq.to(device), sl.to(device), ls.to(device))).cpu().numpy()
                preds.append(p)
                ys.append(y.numpy())
        p_all = np.concatenate(preds)
        y_all = np.concatenate(ys)
        auc = roc_auc_score(y_all, p_all)
        if auc > best_auc:
            best_auc = auc
            best_state = {k: v.cpu().clone() for k, v in model.state_dict().items()}
        if ep in (1, 6, 12, 18, epochs):
            print(f"    [PyTorch {device}] epoch {ep:2d}/{epochs} | val_AUC={auc:.4f} (best={best_auc:.4f})", flush=True)

    model.load_state_dict(best_state)
    model.to(device)
    model.eval()
    print(f"    Finished PyTorch training in {time.time() - t0:.2f}s (best val AUC={best_auc:.4f})", flush=True)
    return model


def predict_pytorch(model, d, device) -> np.ndarray:
    ds = FoldedSeqDataset(d["seq"], d["slen"], d["f0"][:, 0], d["y"])
    dl = DataLoader(ds, batch_size=512, shuffle=False)
    preds = []
    model.eval()
    with torch.no_grad():
        for sq, sl, ls, _ in dl:
            p = torch.sigmoid(model(sq.to(device), sl.to(device), ls.to(device))).cpu().numpy()
            preds.append(p)
    return np.concatenate(preds)


def eval_preds(y_true, y_prob) -> Dict:
    return {
        "roc_auc": round(float(roc_auc_score(y_true, y_prob)), 5),
        "pr_auc": round(float(average_precision_score(y_true, y_prob)), 5),
        "brier": round(float(brier_score_loss(y_true, y_prob)), 5),
        "mean_pred": round(float(np.mean(y_prob)), 5),
        "true_rate": round(float(np.mean(y_true)), 5),
    }


def concat_dicts(ds_list):
    keys = ds_list[0].keys()
    return {k: np.concatenate([d[k] for d in ds_list], axis=0) for k in keys}


def slice_dict(d, idxs):
    return {k: v[idxs] for k, v in d.items()}


def score_trajectory(seed: int, max_steps: int, gbdt0, gbdt1, pt_model, device):
    """Score every intermediate state along a seed's trajectory."""
    cur = seed
    rows = []
    for step in range(max_steps + 1):
        s = str(cur)
        is_p = (s == s[::-1]) and (step > 0)
        f0, f1 = extract_features(cur)
        p_gbdt0 = float(gbdt0.predict_proba(f0.reshape(1, -1))[0, 1])
        p_gbdt1 = float(gbdt1.predict_proba(f1.reshape(1, -1))[0, 1])
        sq, sl = encode_folded_sequence(cur, max_half=16)
        with torch.no_grad():
            t_sq = torch.from_numpy(sq).unsqueeze(0).to(device)
            t_sl = torch.tensor([sl], dtype=torch.long, device=device)
            t_ls = torch.tensor([float(len(s))], dtype=torch.float32, device=device)
            p_pt = float(torch.sigmoid(pt_model(t_sq, t_sl, t_ls)).item())
        rows.append({
            "step": step,
            "digits": len(s),
            "carry_asym": int(f0[15]),
            "p_gbdt0": round(p_gbdt0, 5),
            "p_gbdt1": round(p_gbdt1, 5),
            "p_conv_bigru": round(p_pt, 5),
            "is_pal": is_p,
        })
        if is_p:
            break
        cur = cur + int(s[::-1])
    return rows


def main():
    t_start = time.time()
    by_len = generate_thread_disjoint_dataset(seed=2026)

    # Combine L in {5, 6, 7, 8} and split strictly 70/15/15 (every item already has a UNIQUE step-1 orbit!)
    in_dist = concat_dicts([by_len[5], by_len[6], by_len[7], by_len[8]])
    N = len(in_dist["y"])
    rng = np.random.default_rng(2026)
    perm = rng.permutation(N)
    n_tr = int(0.70 * N)
    n_va = int(0.15 * N)
    tr = slice_dict(in_dist, perm[:n_tr])
    va = slice_dict(in_dist, perm[n_tr:n_tr + n_va])
    te = slice_dict(in_dist, perm[n_tr + n_va:])
    ood9 = by_len[9]
    ood10 = by_len[10]

    print(f"\nSplit sizes: train={len(tr['y']):,}, val={len(va['y']):,}, test(L5-8)={len(te['y']):,}, OOD(L9)={len(ood9['y']):,}, OOD(L10)={len(ood10['y']):,}")

    # 1. Baseline: Length-only Logistic Regression
    lr_len = LogisticRegression()
    lr_len.fit(tr["f0"][:, :1], tr["y"])

    # 2. Logistic Regression on 0-step features
    lr_0 = make_pipeline(StandardScaler(), LogisticRegression(max_iter=1000))
    lr_0.fit(tr["f0"], tr["y"])

    # 3. GBDT on 0-step features
    gbdt_0 = HistGradientBoostingClassifier(max_iter=350, max_depth=6, learning_rate=0.06, random_state=42)
    gbdt_0.fit(tr["f0"], tr["y"])

    # 4. GBDT on 0-step + 1-step structural features
    gbdt_1 = HistGradientBoostingClassifier(max_iter=350, max_depth=6, learning_rate=0.06, random_state=42)
    gbdt_1.fit(tr["f1"], tr["y"])

    # 5. PyTorch FoldedConvTransformer on Apple Silicon MPS
    device = torch.device("mps" if torch.backends.mps.is_available() else "cpu")
    print(f"\nTraining PyTorch FoldedConvTransformer on device={device}...")
    pt_model = train_pytorch_model(tr, va, device)

    # Evaluate ALL models across In-Dist Test (L=5..8), OOD L=9, OOD L=10!
    eval_sets = [("test_L5_8", te), ("OOD_L9", ood9), ("OOD_L10", ood10)]
    results = {}
    for mname, fn in [
        ("Length_Only_Prior", lambda d: lr_len.predict_proba(d["f0"][:, :1])[:, 1]),
        ("LogReg_0step", lambda d: lr_0.predict_proba(d["f0"])[:, 1]),
        ("GBDT_0step", lambda d: gbdt_0.predict_proba(d["f0"])[:, 1]),
        ("PyTorch_FoldedConvTransformer_0step", lambda d: predict_pytorch(pt_model, d, device)),
        ("GBDT_0step_plus_1step", lambda d: gbdt_1.predict_proba(d["f1"])[:, 1]),
    ]:
        results[mname] = {}
        for sname, d in eval_sets:
            probs = fn(d)
            results[mname][sname] = eval_preds(d["y"], probs)

    print("\n================ PILLAR 3 ML CONVERGENCE PREDICTION RESULTS ================")
    print(f"{'Model':32s} | {'Test(L5-8) AUC':>14s} | {'OOD L=9 AUC':>11s} | {'OOD L=10 AUC':>12s} | {'Test Brier':>10s}")
    print("-" * 92)
    for mname, res in results.items():
        print(f"{mname:32s} | {res['test_L5_8']['roc_auc']:14.4f} | {res['OOD_L9']['roc_auc']:11.4f} | "
              f"{res['OOD_L10']['roc_auc']:12.4f} | {res['test_L5_8']['brier']:10.4f}")

    # Permutation feature importance on GBDT_0step (test set)
    perm_imp = permutation_importance(gbdt_0, te["f0"], te["y"], n_repeats=8, scoring="roc_auc", random_state=42)
    imp_rows = sorted(
        [(FEAT0_NAMES[i], float(perm_imp.importances_mean[i]), float(perm_imp.importances_std[i])) for i in range(len(FEAT0_NAMES))],
        key=lambda x: x[1],
        reverse=True,
    )
    print("\nTop 8 Features Driving Convergence (Permutation AUC Importance, 0-step GBDT):")
    for name, mean_i, std_i in imp_rows[:8]:
        print(f"  {name:22s}: +{mean_i:.4f} ± {std_i:.4f} AUC")

    # Score famous trajectories: 196 (Lychrel candidate) vs 89 (24 steps), 10911 (55 steps), 9008299 (96 steps)
    traj_196 = score_trajectory(196, 35, gbdt_0, gbdt_1, pt_model, device)
    traj_89 = score_trajectory(89, 30, gbdt_0, gbdt_1, pt_model, device)
    traj_10911 = score_trajectory(10911, 60, gbdt_0, gbdt_1, pt_model, device)
    traj_9008299 = score_trajectory(9008299, 100, gbdt_0, gbdt_1, pt_model, device)

    print("\nTrajectory Probability Snapshots (PyTorch FoldedConvTransformer 0-step P(converges)):")
    print(f"  196     (Lychrel): step 0 -> {traj_196[0]['p_conv_bigru']:.3f}, step 10 (L={traj_196[10]['digits']}) -> {traj_196[10]['p_conv_bigru']:.3f}, "
          f"step 20 (L={traj_196[20]['digits']}) -> {traj_196[20]['p_conv_bigru']:.3f}, step 35 (L={traj_196[35]['digits']}) -> {traj_196[35]['p_conv_bigru']:.3f}")
    print(f"  89      (24 stp):  step 0 -> {traj_89[0]['p_conv_bigru']:.3f}, step 22 -> {traj_89[22]['p_conv_bigru']:.3f}, step 23 (1 step before pal!) -> {traj_89[23]['p_conv_bigru']:.3f}")
    print(f"  10911   (55 stp):  step 0 -> {traj_10911[0]['p_conv_bigru']:.3f}, step 53 -> {traj_10911[53]['p_conv_bigru']:.3f}, step 54 (1 step before pal!) -> {traj_10911[54]['p_conv_bigru']:.3f}")
    print(f"  9008299 (96 stp):  step 0 -> {traj_9008299[0]['p_conv_bigru']:.3f}, step 94 -> {traj_9008299[94]['p_conv_bigru']:.3f}, step 95 (1 step before pal!) -> {traj_9008299[95]['p_conv_bigru']:.3f}")

    # Save full JSON report
    report = {
        "device": str(device),
        "elapsed_sec": round(time.time() - t_start, 2),
        "dataset_conv_rates_by_length": {str(L): round(float(np.mean(by_len[L]["y"])), 5) for L in sorted(by_len.keys())},
        "model_metrics": results,
        "feature_importance_0step": [{"feature": n, "auc_drop_mean": round(m, 5), "auc_drop_std": round(s, 5)} for n, m, s in imp_rows],
        "trajectories": {
            "196": traj_196,
            "89": traj_89,
            "10911": traj_10911,
            "9008299": traj_9008299,
        },
    }
    with open(OUT_JSON, "w") as f:
        json.dump(report, f, indent=2)

    # Generate 4-panel publication-quality ML figure
    plt.rcParams.update({"font.size": 10, "axes.grid": True, "grid.alpha": 0.28})
    fig, axes = plt.subplots(2, 2, figsize=(13.5, 9.5), dpi=160)

    # Panel A: Model ROC-AUC Comparison (In-Dist vs OOD L=9 & L=10)
    ax = axes[0, 0]
    mnames = list(results.keys())
    short_labels = ["Length\nPrior", "LogReg\n(0-step)", "GBDT\n(0-step)", "PyTorch\nTransf.\n(0-step)", "GBDT\n(0+1 step)"]
    x = np.arange(len(mnames))
    w = 0.25
    ax.bar(x - w, [results[m]["test_L5_8"]["roc_auc"] for m in mnames], width=w, label="In-Dist Test (L=5..8)", color="#2563eb")
    ax.bar(x, [results[m]["OOD_L9"]["roc_auc"] for m in mnames], width=w, label="OOD Unseen L=9", color="#059669")
    ax.bar(x + w, [results[m]["OOD_L10"]["roc_auc"] for m in mnames], width=w, label="OOD Unseen L=10", color="#d97706")
    ax.set_xticks(x)
    ax.set_xticklabels(short_labels, fontsize=8.5)
    ax.set_ylim(0.45, 1.0)
    ax.set_ylabel("ROC-AUC")
    ax.set_title("A. Thread-Disjoint & OOD Length Generalization (ROC-AUC)")
    ax.legend(fontsize=8.5, loc="lower right")

    # Panel B: Permutation Feature Importance (0-step GBDT)
    ax = axes[0, 1]
    top_k = imp_rows[:10][::-1]
    ax.barh([r[0] for r in top_k], [r[1] for r in top_k], xerr=[r[2] for r in top_k], color="#7c3aed", alpha=0.88)
    ax.set_xlabel("Permutation ROC-AUC Drop")
    ax.set_title("B. Physical Drivers of Convergence (0-Step Feature Importance)")

    # Panel C: Convergence Rate vs Digit Length L
    ax = axes[1, 0]
    Ls = sorted(by_len.keys())
    cr = [float(np.mean(by_len[L]["y"])) for L in Ls]
    ax.plot(Ls, cr, "o-", color="#0f766e", linewidth=2.2, markersize=6, label="Empirical P(converges <= 300 steps)")
    ax.plot(Ls, [1 - c for c in cr], "s--", color="#dc2626", linewidth=2.0, markersize=6, label="Lychrel Candidate Fraction")
    ax.set_xlabel("Starting Digit Length $L$")
    ax.set_ylabel("Fraction of Unique Orbits")
    ax.set_title("C. Phase Transition: Lychrel Density Grows Rapidly with Length $L$")
    ax.legend(fontsize=8.5)

    # Panel D: Predicted Convergence Probability Along Live Trajectories (196 vs 89 vs 10911)
    ax = axes[1, 1]
    ax.plot([r["step"] for r in traj_196], [r["p_conv_bigru"] for r in traj_196], "o-", color="#dc2626", markersize=3.5, linewidth=1.8, label="196 (Lychrel candidate)")
    ax.plot([r["step"] for r in traj_89[:-1]], [r["p_conv_bigru"] for r in traj_89[:-1]], "s-", color="#2563eb", markersize=4, linewidth=1.8, label="89 (converges at step 24)")
    ax.plot([r["step"] for r in traj_10911[:-1]], [r["p_conv_bigru"] for r in traj_10911[:-1]], "^-", color="#059669", markersize=3.5, linewidth=1.6, label="10911 (converges at step 55)")
    ax.set_xlabel("Iteration Step $k$")
    ax.set_ylabel("Predicted $P(\\mathrm{converges} \\mid x_k)$")
    ax.set_title("D. Live Trajectory Scoring (PyTorch FoldedConvTransformer)")
    ax.set_ylim(-0.03, 1.05)
    ax.legend(fontsize=8.5, loc="center right")

    plt.tight_layout()
    plt.savefig(OUT_PNG, dpi=160)
    plt.close()
    print(f"\nSaved ML report to {OUT_JSON} and plot to {OUT_PNG}")


if __name__ == "__main__":
    main()
