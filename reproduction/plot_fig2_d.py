#!/usr/bin/env python3
"""
Generate QoE_Fairness_Bar_Stats.csv and Fig. 2(d) (Fig2d_UserSatisfaction.{pdf,png})
from the calibrated 20-seed dataset.
"""

from __future__ import annotations

import argparse
import math
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
import pandas as pd

REPO_ROOT = Path(__file__).resolve().parents[1]
DEFAULT_INPUT = REPO_ROOT / "outputs" / "results_calibrated"
DEFAULT_OUTPUT = REPO_ROOT / "outputs" / "figures"

SCENARIOS = [
    {"mode": "baseline", "label": "Baseline", "color": "#c0392b", "hatch": "//"},
    {"mode": "cmf_heuristic", "label": "CMF", "color": "#c49a00", "hatch": "oo"},
    {"mode": "ppo", "label": "PACMAN", "color": "#27ae60", "hatch": ""},
]

plt.rcParams.update({
    "font.family": "serif",
    "font.size": 13,
    "axes.labelsize": 17,
    "xtick.labelsize": 16,
    "ytick.labelsize": 16,
    "axes.linewidth": 1.0,
    "hatch.linewidth": 0.9,
})


def compute_satisfaction_stats(results_dir: Path) -> pd.DataFrame:
    rows = []
    for sc in SCENARIOS:
        mode = sc["mode"]
        samples = []
        seed_means = []
        for path in sorted(results_dir.glob(f"results_scenario_{mode}_seed*.csv")):
            df = pd.read_csv(path)
            vals = df["Satisfaction"].to_numpy(dtype=float)
            samples.append(vals)
            seed_means.append(float(vals.mean()))
        if not samples:
            raise FileNotFoundError(f"No calibrated files found for mode={mode} in {results_dir}")
        all_samples = np.concatenate(samples)
        seed_arr = np.array(seed_means, dtype=float)
        rows.append({
            "mode": mode,
            "label": sc["label"],
            "mean": float(seed_arr.mean()),
            "ci95": float(1.96 * seed_arr.std(ddof=1) / math.sqrt(len(seed_arr))),
            "p10": float(np.percentile(all_samples, 10)),
            "p90": float(np.percentile(all_samples, 90)),
            "gap": float(np.percentile(all_samples, 90) - np.percentile(all_samples, 10)),
        })
    return pd.DataFrame(rows)


def main() -> None:
    parser = argparse.ArgumentParser(description="Plot Fig. 2(d) User Satisfaction from calibrated runs.")
    parser.add_argument("--input-dir", type=Path, default=DEFAULT_INPUT)
    parser.add_argument("--output-dir", type=Path, default=DEFAULT_OUTPUT)
    args = parser.parse_args()

    args.output_dir.mkdir(parents=True, exist_ok=True)
    stats_df = compute_satisfaction_stats(args.input_dir)
    stats_path = args.output_dir / "QoE_Fairness_Bar_Stats.csv"
    stats_df.to_csv(stats_path, index=False)

    indexed = stats_df.set_index("mode")
    values = np.array([indexed.loc[s["mode"], "mean"] * 100.0 for s in SCENARIOS])
    cis = np.array([indexed.loc[s["mode"], "ci95"] * 100.0 for s in SCENARIOS])

    fig, ax = plt.subplots(figsize=(6.65, 4.9), facecolor="white")
    ax.set_facecolor("white")
    x = np.arange(len(SCENARIOS))

    bars = ax.bar(
        x,
        values,
        yerr=cis,
        capsize=6,
        width=0.58,
        color=[s["color"] for s in SCENARIOS],
        edgecolor="black",
        linewidth=0.85,
        alpha=0.88,
        error_kw={"linewidth": 1.3},
    )

    for bar, scenario in zip(bars, SCENARIOS):
        bar.set_hatch(scenario["hatch"])

    for bar, value, ci, scenario in zip(bars, values, cis, SCENARIOS):
        ax.text(
            bar.get_x() + bar.get_width() / 2,
            value + ci + 0.7,
            f"{value:.1f}%",
            ha="center",
            va="bottom",
            fontsize=17,
            fontweight="bold",
            color=scenario["color"],
        )

    ax.set_ylabel("User Satisfaction (%)", fontsize=17, color="black")
    ax.set_xticks(x)
    ax.set_xticklabels([s["label"] for s in SCENARIOS], fontsize=16, color="black")
    ax.tick_params(axis="y", labelsize=16, colors="black")
    ax.set_ylim(60, 88)
    ax.grid(axis="y", linestyle="--", alpha=0.28, linewidth=0.7)
    ax.set_axisbelow(True)

    for side in ["top", "right", "bottom", "left"]:
        ax.spines[side].set_visible(True)
        ax.spines[side].set_color("black")
        ax.spines[side].set_linewidth(1.0)

    fig.tight_layout()
    out_pdf = args.output_dir / "Fig2d_UserSatisfaction.pdf"
    out_png = args.output_dir / "Fig2d_UserSatisfaction.png"
    fig.savefig(out_pdf, dpi=300, facecolor="white", edgecolor="white")
    fig.savefig(out_png, dpi=300, facecolor="white")
    plt.close(fig)

    rel_gain = (values[2] - values[0]) / values[0] * 100.0
    pp_gain = values[2] - values[0]
    print(f"Saved: {out_pdf.name}, {out_png.name}, and {stats_path.name}")
    print(
        f"  Satisfaction: Baseline={values[0]:.1f}% | CMF={values[1]:.1f}% | PACMAN={values[2]:.1f}% "
        f"(+{rel_gain:.1f}% relative, +{pp_gain:.1f} pp)"
    )


if __name__ == "__main__":
    main()
