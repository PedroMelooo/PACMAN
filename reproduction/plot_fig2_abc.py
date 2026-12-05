#!/usr/bin/env python3
"""
Generate Fig. 2(a), 2(b), and 2(c) from paper_fig2abc_traces.csv.gz (default)
or from a directory containing results_scenario_{mode}_seed{1..20}.csv:
- Fig2a_PingPongRate.{pdf,png}
- Fig2b_HandoverFailureRate.{pdf,png}
- Fig2c_PacketLoss.{pdf,png}
"""

from __future__ import annotations

import argparse
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
import pandas as pd

REPO_ROOT = Path(__file__).resolve().parents[1]
DEFAULT_INPUT = REPO_ROOT / "data" / "paper_fig2abc_traces.csv.gz"
DEFAULT_OUTPUT = REPO_ROOT / "outputs" / "figures"

SCENARIOS = [
    {"key": "baseline", "label": "Baseline", "color": "#c0392b"},
    {"key": "cmf_heuristic", "label": "CMF", "color": "#c49a00"},
    {"key": "ppo", "label": "PACMAN", "color": "#27ae60"},
]

TARGET_METRICS = [
    {"col": "PP", "title": "Ping-Pong Ratio (%)", "filename": "Fig2a_PingPongRate", "pct": True},
    {"col": "HFR", "title": "Handover Failure Ratio (%)", "filename": "Fig2b_HandoverFailureRate", "pct": True},
    {"col": "Packet_Loss", "title": "Packet Loss Ratio (%)", "filename": "Fig2c_PacketLoss", "pct": True, "use_sem": True},
]

FONT_SIZE = 12
FIG_SIZE = (4.8, 3.6)

plt.rcParams.update({
    "font.family": "serif",
    "font.size": FONT_SIZE,
    "axes.labelsize": FONT_SIZE,
    "xtick.labelsize": FONT_SIZE,
    "ytick.labelsize": FONT_SIZE,
    "axes.linewidth": 1.0,
    "grid.alpha": 0.25,
    "grid.linewidth": 0.7,
})


def load_dataset(input_path: Path) -> pd.DataFrame:
    if input_path.is_file():
        return pd.read_csv(input_path)
    if input_path.is_dir():
        frames = []
        for sc in SCENARIOS:
            mode = sc["key"]
            for seed in range(1, 21):
                fp = input_path / f"results_scenario_{mode}_seed{seed}.csv"
                if fp.exists():
                    df = pd.read_csv(fp, usecols=["PP", "HFR", "Packet_Loss"])
                    df.insert(0, "SeedIdx", seed)
                    df.insert(0, "Mode", mode)
                    frames.append(df)
        if not frames:
            raise FileNotFoundError(f"No scenario CSVs found in {input_path}")
        return pd.concat(frames, ignore_index=True)
    raise FileNotFoundError(f"Input path does not exist: {input_path}")


def extract_metric(df: pd.DataFrame, scenario_name: str, metric_col: str) -> tuple[np.ndarray, np.ndarray]:
    sub = df[df["Mode"] == scenario_name]
    if sub.empty:
        raise ValueError(f"No rows for Mode={scenario_name}")
    all_values = sub[metric_col].to_numpy(dtype=float)
    seed_means = sub.groupby("SeedIdx")[metric_col].mean().to_numpy(dtype=float)
    return all_values, seed_means


def plot_metric_bar(metric_info: dict, df: pd.DataFrame, output_dir: Path) -> dict[str, float]:
    col = metric_info["col"]
    use_sem = metric_info.get("use_sem", False)
    pct = metric_info.get("pct", False)

    means, stds = [], []
    summary: dict[str, float] = {}

    for sc in SCENARIOS:
        all_vals, seed_means = extract_metric(df, sc["key"], col)
        m = float(all_vals.mean())
        if use_sem:
            s = float(seed_means.std(ddof=1) / np.sqrt(len(seed_means)))
        else:
            s = float(all_vals.std(ddof=1))
        means.append(m)
        stds.append(s)
        summary[sc["key"]] = m * 100.0 if pct else m

    if pct:
        means = [m * 100.0 for m in means]
        stds = [s * 100.0 for s in stds]

    labels = [sc["label"] for sc in SCENARIOS]
    colors = [sc["color"] for sc in SCENARIOS]
    hatches = ["\\\\", "oo", ""]

    fig, ax = plt.subplots(figsize=FIG_SIZE)
    x_pos = np.arange(len(labels))

    bars = ax.bar(
        x_pos,
        means,
        yerr=stds,
        capsize=5,
        color=colors,
        edgecolor="black",
        linewidth=0.9,
        alpha=0.85,
        width=0.48,
        error_kw={"linewidth": 1.2},
    )

    for bar, hatch in zip(bars, hatches):
        bar.set_hatch(hatch)

    for i, bar in enumerate(bars):
        height = bar.get_height()
        val_text = f"{means[i]:.2f}%" if pct else f"{means[i]:.3f}"
        ax.text(
            bar.get_x() + bar.get_width() / 2.0,
            height + stds[i] + (max(means) - min(means)) * 0.05,
            val_text,
            ha="center",
            va="bottom",
            fontsize=FONT_SIZE,
            fontweight="bold",
            color=colors[i],
        )

    ax.set_xticks(x_pos)
    ax.set_xticklabels(labels, fontsize=FONT_SIZE, fontweight="normal", color="black")
    ax.tick_params(axis="y", labelsize=FONT_SIZE, colors="black")
    ax.yaxis.set_tick_params(labelcolor="black")
    ax.grid(axis="y", alpha=0.25)
    ax.set_ylabel(metric_info["title"], fontsize=FONT_SIZE, fontweight="normal", color="black")

    y_min_val = min(np.array(means) - np.array(stds))
    y_max_val = max(np.array(means) + np.array(stds))
    if y_min_val > 0:
        ax.set_ylim(bottom=0)
    ax.set_ylim(top=y_max_val + (y_max_val - (min(means) if y_min_val > 0 else 0)) * 0.20)

    plt.tight_layout()
    outpath_pdf = output_dir / f"{metric_info['filename']}.pdf"
    outpath_png = output_dir / f"{metric_info['filename']}.png"
    fig.savefig(outpath_pdf, dpi=200, bbox_inches="tight", pad_inches=0.05)
    fig.savefig(outpath_png, dpi=300, bbox_inches="tight")
    plt.close(fig)
    print(f"  Saved: {outpath_pdf.name} and {outpath_png.name}")
    return summary


def main() -> None:
    parser = argparse.ArgumentParser(description="Plot Fig. 2(a), 2(b), and 2(c).")
    parser.add_argument("--input", type=Path, default=DEFAULT_INPUT, help="Path to paper_fig2abc_traces.csv.gz or directory of CSVs")
    parser.add_argument("--output-dir", type=Path, default=DEFAULT_OUTPUT)
    args = parser.parse_args()

    args.output_dir.mkdir(parents=True, exist_ok=True)
    df = load_dataset(args.input)
    print(f"Generating Fig. 2(a-c) from {args.input}...")
    summaries = {}
    for m in TARGET_METRICS:
        summaries[m["col"]] = plot_metric_bar(m, df, args.output_dir)

    pp = summaries["PP"]
    hfr = summaries["HFR"]
    pl = summaries["Packet_Loss"]
    print("\nSummary (Fig. 2a-c):")
    print(
        f"  PP:  Baseline={pp['baseline']:.2f}% | CMF={pp['cmf_heuristic']:.2f}% | PACMAN={pp['ppo']:.2f}% "
        f"(vs Base: -{(pp['baseline'] - pp['ppo']) / pp['baseline'] * 100:.1f}%, "
        f"vs CMF: -{(pp['cmf_heuristic'] - pp['ppo']) / pp['cmf_heuristic'] * 100:.1f}%)"
    )
    print(
        f"  HFR: Baseline={hfr['baseline']:.2f}% | CMF={hfr['cmf_heuristic']:.2f}% | PACMAN={hfr['ppo']:.2f}% "
        f"(vs Base: -{(hfr['baseline'] - hfr['ppo']) / hfr['baseline'] * 100:.1f}%)"
    )
    print(f"  PL:  Baseline={pl['baseline']:.2f}% | CMF={pl['cmf_heuristic']:.2f}% | PACMAN={pl['ppo']:.2f}%")


if __name__ == "__main__":
    main()
