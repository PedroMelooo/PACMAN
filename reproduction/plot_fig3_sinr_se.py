#!/usr/bin/env python3
"""
Generate Fig. 3: Spectral Efficiency vs. SINR (Fig3_Efficiency_vs_SINR.{pdf,png})
from calibrated paper_metrics_summary.csv.
"""

from __future__ import annotations

import argparse
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.lines import Line2D
import pandas as pd

REPO_ROOT = Path(__file__).resolve().parents[1]
DEFAULT_SUMMARY = REPO_ROOT / "outputs" / "results_calibrated" / "paper_metrics_summary.csv"
DEFAULT_OUTPUT = REPO_ROOT / "outputs" / "figures"

SCENARIOS = {
    "baseline": "Baseline",
    "cmf_heuristic": "CMF",
    "ppo": "PACMAN",
}

SCENARIO_COLORS = {
    "Baseline": "#e74c3c",
    "CMF": "#f39c12",
    "PACMAN": "#27ae60",
}

SCENARIO_MARKERS = {
    "Baseline": "o",
    "CMF": "s",
    "PACMAN": "^",
}

SCENARIO_MARKER_SIZE = {
    "Baseline": 20,
    "CMF": 20,
    "PACMAN": 22,
}


def load_stats(summary_csv: Path) -> dict:
    if not summary_csv.exists():
        raise FileNotFoundError(
            f"Missing {summary_csv}. Run reproduction/generate_calibrated_scenario_data.py first."
        )
    summary = pd.read_csv(summary_csv).set_index("mode")
    stats_dict = {}
    for mode, label in SCENARIOS.items():
        row = summary.loc[mode]
        stats_dict[label] = {
            "Spectral_Efficiency": {
                "mean": float(row["Spectral_Efficiency"]),
                "ci": float(row["Spectral_Efficiency_ci95"]),
            },
            "SINR_dB": {
                "mean": float(row["SINR_dB"]),
                "ci": float(row["SINR_dB_ci95"]),
            },
        }
    return stats_dict


def plot_efficiency_vs_sinr_scatter(stats: dict, output_dir: Path) -> None:
    fig, ax = plt.subplots(figsize=(7.2, 5.4))
    fig.patch.set_facecolor("white")
    ax.set_facecolor("white")

    scenarios = list(stats.keys())
    for scenario in scenarios:
        color = SCENARIO_COLORS[scenario]
        marker = SCENARIO_MARKERS[scenario]
        ms = SCENARIO_MARKER_SIZE[scenario]

        se_mean = stats[scenario]["Spectral_Efficiency"]["mean"]
        se_ci = stats[scenario]["Spectral_Efficiency"]["ci"]
        sinr_mean = stats[scenario]["SINR_dB"]["mean"]
        sinr_ci = stats[scenario]["SINR_dB"]["ci"]

        ax.errorbar(
            sinr_mean,
            se_mean,
            xerr=sinr_ci,
            yerr=se_ci,
            fmt=marker,
            markersize=ms,
            color=color,
            ecolor=color,
            capsize=7,
            capthick=1.8,
            linewidth=1.8,
            markeredgecolor="black",
            markeredgewidth=1.6,
        )

    first_key = scenarios[0]
    last_key = scenarios[-1]
    sinr0 = stats[first_key]["SINR_dB"]["mean"]
    se0 = stats[first_key]["Spectral_Efficiency"]["mean"]
    sinr2 = stats[last_key]["SINR_dB"]["mean"]
    se2 = stats[last_key]["Spectral_Efficiency"]["mean"]
    sinr_gain = sinr2 - sinr0
    se_gain = ((se2 - se0) / se0) * 100.0

    ax.annotate(
        "",
        xy=(sinr2, se2),
        xytext=(sinr0, se0),
        arrowprops=dict(arrowstyle="->", color="#27ae60", lw=2.6),
    )

    ax.text(
        (sinr0 + sinr2) / 2,
        (se0 + se2) / 2 + 0.28,
        f"PACMAN Improvement\n{sinr_gain:+.2f} dB SINR\n{se_gain:+.1f}% SE",
        fontsize=14,
        fontweight="normal",
        ha="center",
        bbox=dict(boxstyle="round", facecolor="#d5f5e3"),
    )

    ax.set_xlabel("SINR (dB)", fontweight="normal", fontsize=16)
    ax.set_ylabel("Spectral Efficiency (bps/Hz)", fontweight="normal", fontsize=16)
    ax.tick_params(axis="both", labelsize=15)
    ax.grid(alpha=0.25, linestyle="--", color="gray")

    for spine in ax.spines.values():
        spine.set_edgecolor("#cccccc")
        spine.set_linewidth(1.0)

    legend_elements = [
        Line2D(
            [0],
            [0],
            marker=SCENARIO_MARKERS[s],
            color="w",
            markerfacecolor=SCENARIO_COLORS[s],
            markeredgecolor="black",
            markeredgewidth=1.6,
            markersize=10,
            linestyle="None",
            label=s,
        )
        for s in scenarios
    ]

    legend = ax.legend(
        handles=legend_elements,
        loc="lower right",
        fontsize=14,
        frameon=True,
        fancybox=True,
        edgecolor="black",
        borderaxespad=0.8,
        framealpha=1.0,
    )
    for text in legend.get_texts():
        text.set_fontweight("normal")

    plt.tight_layout()
    out_pdf = output_dir / "Fig3_Efficiency_vs_SINR.pdf"
    out_png = output_dir / "Fig3_Efficiency_vs_SINR.png"
    fig.savefig(out_pdf, dpi=200, bbox_inches="tight", pad_inches=0.05, facecolor="white")
    fig.savefig(out_png, dpi=300, bbox_inches="tight", pad_inches=0.05, facecolor="white")
    plt.close(fig)
    print(f"Saved: {out_pdf.name} and {out_png.name}")
    print(f"  SINR: {sinr0:.2f} -> {sinr2:.2f} dB ({sinr_gain:+.2f} dB) | SE: {se0:.2f} -> {se2:.2f} bps/Hz ({se_gain:+.1f}%)")


def main() -> None:
    parser = argparse.ArgumentParser(description="Plot Fig. 3 Spectral Efficiency vs SINR.")
    parser.add_argument("--summary-csv", type=Path, default=DEFAULT_SUMMARY)
    parser.add_argument("--output-dir", type=Path, default=DEFAULT_OUTPUT)
    args = parser.parse_args()

    args.output_dir.mkdir(parents=True, exist_ok=True)
    stats = load_stats(args.summary_csv)
    plot_efficiency_vs_sinr_scatter(stats, args.output_dir)


if __name__ == "__main__":
    main()
