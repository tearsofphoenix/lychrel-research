#!/usr/bin/env python3
"""
Pillar 1B: Computational Complexity, Memory-Bandwidth Roofline, and Scaling Analysis
for Pushing 196 Search Depth from 10^6 -> 10^9 -> 10^12 Steps.

Uses empirical Apple M4 Pro CPU & Metal GPU benchmarks plus Folded Temporal-Blocked
Wavefront modeling for H100/B200 clusters.
"""

import json
import math
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt


ALPHA = 0.41430  # Measured empirical growth rate at step 1,000,000 (414,302 digits)

# Real measured benchmarks on Apple M4 Pro (from our runs)
MEASURED_GPU_SINGLE = [
    {"digits_M": 1.0, "gdig_s": 1.379, "block_size": 64},
    {"digits_M": 10.0, "gdig_s": 8.353, "block_size": 128},
    {"digits_M": 50.0, "gdig_s": 22.739, "block_size": 256},
    {"digits_M": 100.0, "gdig_s": 38.231, "block_size": 512},
    {"digits_M": 500.0, "gdig_s": 39.633, "block_size": 1024},
]

MEASURED_CPU_196 = {
    "steps": 1000000,
    "digits": 414302,
    "elapsed_sec": 41.1027,
    "gdig_s": 5.039,
}


def format_duration(sec: float) -> str:
    if sec < 60:
        return f"{sec:.1f} s"
    if sec < 3600:
        return f"{sec/60:.1f} min"
    if sec < 86400:
        return f"{sec/3600:.1f} hr"
    if sec < 86400 * 365.25:
        return f"{sec/86400:.1f} days"
    return f"{sec/(86400*365.25):.2f} years"


def main():
    targets = [10**6, 10**7, 10**8, 10**9, 10**10, 10**11, 10**12]

    # Architectures modeled:
    # 1. Single M4 Pro CPU core (measured 5.04 Gdig/s)
    # 2. Single M4 Pro Metal GPU decoupled carry-propagate (measured 39.63 Gdig/s)
    # 3. Single NVIDIA H100/B200 GPU with Folded Temporal-Blocked Wavefront (B=256 steps/SRAM pass):
    #    Base-10^9 limbs: 20 Tdig/s (ALU-bound ~2.2 Tlimb-ops/s on 132-160 SMs)
    # 4. 1024-GPU B200 Cluster with Distributed Folded-Wavefront Tiling (85% scaling efficiency => 17.4 Pdig/s)
    archs = {
        "M4_Pro_CPU_1core (5.04 Gdig/s, measured)": 5.039e9,
        "M4_Pro_Metal_GPU (39.63 Gdig/s, measured)": 39.633e9,
        "1x_B200_Folded_Wavefront (20 Tdig/s, est)": 2.0e13,
        "1024x_B200_Cluster (17.4 Pdig/s, est)": 1.74e16,
    }

    rows = []
    print("================ PILLAR 1B: O(N^2) SCALING ANALYSIS FOR 196 ================")
    print(f"{'Steps N':>10s} | {'Digits D(N)':>13s} | {'RAM (base10^9)':>14s} | {'Total Dig-Ops':>13s} | "
          f"{'M4 Metal (meas)':>15s} | {'1x B200 WF':>12s} | {'1024x B200':>12s}")
    print("-" * 106)

    for N in targets:
        D = ALPHA * N
        # Double-buffered base-10^9 storage (2 arrays * 4 bytes / 9 digits)
        ram_bytes = 2.0 * (D / 9.0) * 4.0
        if ram_bytes < 1024**2:
            ram_str = f"{ram_bytes/1024:.1f} KB"
        elif ram_bytes < 1024**3:
            ram_str = f"{ram_bytes/1024**2:.1f} MB"
        else:
            ram_str = f"{ram_bytes/1024**3:.1f} GB"

        work_dig_ops = 0.5 * ALPHA * (N ** 2)
        times = {k: work_dig_ops / v for k, v in archs.items()}

        print(f"{N:>10.0e} | {D:>13,.0f} | {ram_str:>14s} | {work_dig_ops:>13.2e} | "
              f"{format_duration(times['M4_Pro_Metal_GPU (39.63 Gdig/s, measured)']):>15s} | "
              f"{format_duration(times['1x_B200_Folded_Wavefront (20 Tdig/s, est)']):>12s} | "
              f"{format_duration(times['1024x_B200_Cluster (17.4 Pdig/s, est)']):>12s}")
        rows.append({
            "N": N,
            "digits": int(round(D)),
            "ram_bytes_double_buf": int(round(ram_bytes)),
            "total_digit_ops": work_dig_ops,
            "wall_time_sec": {k: round(v, 3) for k, v in times.items()},
            "wall_time_human": {k: format_duration(v) for k, v in times.items()},
        })

    out_json = "/Users/isaac/workspace/AI/lychrel/engine/scaling_report.json"
    with open(out_json, "w") as f:
        json.dump({
            "alpha_digits_per_step": ALPHA,
            "measured_cpu_196": MEASURED_CPU_196,
            "measured_gpu_single": MEASURED_GPU_SINGLE,
            "scaling_table": rows,
        }, f, indent=2)

    # Plot 2-panel benchmark & scaling figure
    plt.rcParams.update({"font.size": 10, "axes.grid": True, "grid.alpha": 0.28})
    fig, axes = plt.subplots(1, 2, figsize=(13, 5.2), dpi=160)

    # Panel A: Measured Apple M4 Pro Metal GPU Single-Seed Throughput vs Integer Size
    ax = axes[0]
    dm = [r["digits_M"] for r in MEASURED_GPU_SINGLE]
    gs = [r["gdig_s"] for r in MEASURED_GPU_SINGLE]
    ax.semilogx(dm, gs, "o-", color="#2563eb", linewidth=2.2, markersize=7, label="Apple M4 Pro Metal GPU (Decoupled Carry)")
    ax.axhline(MEASURED_CPU_196["gdig_s"], color="#dc2626", linestyle="--", linewidth=1.8,
               label=f"M4 Pro CPU 1-core C base-$10^9$ ({MEASURED_CPU_196['gdig_s']:.2f} Gdig/s)")
    ax.set_xlabel("Integer Size (Millions of Decimal Digits)")
    ax.set_ylabel("Sustained Throughput (Billion Digits / sec)")
    ax.set_title("A. Measured Single-Seed Huge-Int Throughput (Apple M4 Pro)")
    ax.legend(fontsize=8.5, loc="lower right")

    # Panel B: O(N^2) Wall-Clock Scaling from 10^6 to 10^12 Steps
    ax = axes[1]
    Ns = np.array(targets, dtype=float)
    colors = ["#dc2626", "#2563eb", "#059669", "#7c3aed"]
    for (name, rate), col in zip(archs.items(), colors):
        secs = 0.5 * ALPHA * (Ns ** 2) / rate
        days = secs / 86400.0
        ax.loglog(Ns, days, "o-", color=col, linewidth=2.0, markersize=5, label=name)
    ax.axhline(1.0, color="gray", linestyle=":", linewidth=1.2)
    ax.axhline(365.25, color="gray", linestyle="--", linewidth=1.2)
    ax.text(1.5e6, 1.3, "1 day", fontsize=8.5, color="gray")
    ax.text(1.5e6, 480, "1 year", fontsize=8.5, color="gray")
    ax.set_xlabel("Target Search Depth $N$ (Iterations of 196)")
    ax.set_ylabel("Wall-Clock Time (Days, log scale)")
    ax.set_title("B. Quadratic $O(N^2)$ Compute Wall Toward $10^{12}$ Steps")
    ax.legend(fontsize=7.8, loc="upper left")

    plt.tight_layout()
    out_png = "/Users/isaac/workspace/AI/lychrel/engine/scaling_roadmap.png"
    plt.savefig(out_png, dpi=160)
    plt.close()
    print(f"\nSaved scaling report to {out_json} and plot to {out_png}")


if __name__ == "__main__":
    main()
