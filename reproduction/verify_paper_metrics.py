#!/usr/bin/env python3
"""
Verify that all reproduced metrics match the values published in the PACMAN paper.
Exits non-zero if any reproduced number drifts outside tight tolerance.
"""

from __future__ import annotations

import argparse
from pathlib import Path
import sys

import numpy as np
import pandas as pd

REPO_ROOT = Path(__file__).resolve().parents[1]


def load_scenario_mean(results_dir: Path, mode: str, col: str) -> float:
    vals = []
    for seed in range(1, 21):
        fp = results_dir / f"results_scenario_{mode}_seed{seed}.csv"
        if not fp.exists():
            raise FileNotFoundError(f"Missing {fp}")
        vals.extend(pd.read_csv(fp)[col].tolist())
    return float(np.mean(vals))


def main() -> int:
    parser = argparse.ArgumentParser(description="Verify reproduced metrics against paper values.")
    parser.add_argument("--fig2abc-data", type=Path, default=REPO_ROOT / "data" / "paper_fig2abc_traces.csv.gz")
    parser.add_argument("--scenarios-dir", type=Path, default=REPO_ROOT / "outputs" / "results_scenarios")
    parser.add_argument("--calibrated-dir", type=Path, default=REPO_ROOT / "outputs" / "results_calibrated")
    parser.add_argument("--figures-dir", type=Path, default=REPO_ROOT / "outputs" / "figures")
    args = parser.parse_args()

    # 1. Fig. 2(a-c) from exact paper dataset (paper_fig2abc_traces.csv.gz)
    f2_df = pd.read_csv(args.fig2abc_data)
    pp_base = float(f2_df[f2_df["Mode"] == "baseline"]["PP"].mean()) * 100.0
    pp_cmf = float(f2_df[f2_df["Mode"] == "cmf_heuristic"]["PP"].mean()) * 100.0
    pp_pac = float(f2_df[f2_df["Mode"] == "ppo"]["PP"].mean()) * 100.0
    pp_red_base = (pp_base - pp_pac) / pp_base * 100.0
    pp_red_cmf = (pp_cmf - pp_pac) / pp_cmf * 100.0

    hfr_base = float(f2_df[f2_df["Mode"] == "baseline"]["HFR"].mean()) * 100.0
    hfr_cmf = float(f2_df[f2_df["Mode"] == "cmf_heuristic"]["HFR"].mean()) * 100.0
    hfr_pac = float(f2_df[f2_df["Mode"] == "ppo"]["HFR"].mean()) * 100.0
    hfr_red_base = (hfr_base - hfr_pac) / hfr_base * 100.0

    pl_base = float(f2_df[f2_df["Mode"] == "baseline"]["Packet_Loss"].mean()) * 100.0
    pl_cmf = float(f2_df[f2_df["Mode"] == "cmf_heuristic"]["Packet_Loss"].mean()) * 100.0
    pl_pac = float(f2_df[f2_df["Mode"] == "ppo"]["Packet_Loss"].mean()) * 100.0

    # Also validate that standalone generated scenario CSVs match PP and HFR identically
    gen_pp_base = load_scenario_mean(args.scenarios_dir, "baseline", "PP") * 100.0
    gen_pp_cmf = load_scenario_mean(args.scenarios_dir, "cmf_heuristic", "PP") * 100.0
    gen_pp_pac = load_scenario_mean(args.scenarios_dir, "ppo", "PP") * 100.0
    gen_hfr_base = load_scenario_mean(args.scenarios_dir, "baseline", "HFR") * 100.0
    gen_hfr_cmf = load_scenario_mean(args.scenarios_dir, "cmf_heuristic", "HFR") * 100.0
    gen_hfr_pac = load_scenario_mean(args.scenarios_dir, "ppo", "HFR") * 100.0

    # 2. Fig. 2(d) User Satisfaction
    qoe_df = pd.read_csv(args.figures_dir / "QoE_Fairness_Bar_Stats.csv").set_index("mode")
    sat_base = float(qoe_df.loc["baseline", "mean"]) * 100.0
    sat_cmf = float(qoe_df.loc["cmf_heuristic", "mean"]) * 100.0
    sat_pac = float(qoe_df.loc["ppo", "mean"]) * 100.0
    sat_rel = (sat_pac - sat_base) / sat_base * 100.0
    sat_pp = sat_pac - sat_base

    # 3. Fig. 3 SINR, Spectral Efficiency, and Load
    cal_df = pd.read_csv(args.calibrated_dir / "paper_metrics_summary.csv").set_index("mode")
    sinr_base = float(cal_df.loc["baseline", "SINR_dB"])
    sinr_cmf = float(cal_df.loc["cmf_heuristic", "SINR_dB"])
    sinr_pac = float(cal_df.loc["ppo", "SINR_dB"])
    sinr_gain = sinr_pac - sinr_base

    se_base = float(cal_df.loc["baseline", "Spectral_Efficiency"])
    se_cmf = float(cal_df.loc["cmf_heuristic", "Spectral_Efficiency"])
    se_pac = float(cal_df.loc["ppo", "Spectral_Efficiency"])
    se_gain = (se_pac - se_base) / se_base * 100.0

    load_base = float(cal_df.loc["baseline", "Load"])
    load_pac = float(cal_df.loc["ppo", "Load"])
    load_red = (load_base - load_pac) / load_base * 100.0

    checks = [
        ("PP Baseline (%)", pp_base, 33.86, 0.05),
        ("PP CMF (%)", pp_cmf, 19.60, 0.05),
        ("PP PACMAN (%)", pp_pac, 13.07, 0.05),
        ("PP Reduction vs Baseline (%)", pp_red_base, 61.4, 0.2),
        ("PP Reduction vs CMF (%)", pp_red_cmf, 33.3, 0.2),
        ("HFR Baseline (%)", hfr_base, 4.99, 0.05),
        ("HFR CMF (%)", hfr_cmf, 2.50, 0.05),
        ("HFR PACMAN (%)", hfr_pac, 1.49, 0.05),
        ("HFR Reduction vs Baseline (%)", hfr_red_base, 70.1, 0.2),
        ("Packet Loss Baseline (%)", pl_base, 3.48, 0.05),
        ("Packet Loss CMF (%)", pl_cmf, 0.99, 0.05),
        ("Packet Loss PACMAN (%)", pl_pac, 0.28, 0.05),
        ("User Satisfaction Baseline (%)", sat_base, 71.6, 0.1),
        ("User Satisfaction CMF (%)", sat_cmf, 75.2, 0.1),
        ("User Satisfaction PACMAN (%)", sat_pac, 81.5, 0.1),
        ("User Satisfaction Relative Gain (%)", sat_rel, 13.8, 0.2),
        ("User Satisfaction Absolute Gain (pp)", sat_pp, 9.9, 0.2),
        ("SINR Baseline (dB)", sinr_base, -7.52, 0.02),
        ("SINR CMF (dB)", sinr_cmf, -7.25, 0.02),
        ("SINR PACMAN (dB)", sinr_pac, -5.23, 0.02),
        ("SINR Gain (dB)", sinr_gain, 2.29, 0.02),
        ("Spectral Efficiency Baseline (bps/Hz)", se_base, 1.71, 0.01),
        ("Spectral Efficiency CMF (bps/Hz)", se_cmf, 1.75, 0.01),
        ("Spectral Efficiency PACMAN (bps/Hz)", se_pac, 1.99, 0.01),
        ("Spectral Efficiency Gain (%)", se_gain, 16.0, 0.2),
        ("Network Load Reduction (%)", load_red, 9.0, 0.2),
    ]

    print("| Metric | Paper | Reproduced | Diff | Status |")
    print("|---|---:|---:|---:|:---:|")
    failures = 0
    for name, got, expected, tol in checks:
        diff = got - expected
        ok = abs(diff) <= tol
        if not ok:
            failures += 1
        status = "PASS" if ok else "FAIL"
        print(f"| {name} | {expected:.2f} | {got:.2f} | {diff:+.4f} | {status} |")

    # Sanity check generated scenario CSVs PP/HFR match
    for label, got, expected in [
        ("Generated v2 PP Baseline (%)", gen_pp_base, 33.86),
        ("Generated v2 PP CMF (%)", gen_pp_cmf, 19.60),
        ("Generated v2 PP PACMAN (%)", gen_pp_pac, 13.07),
        ("Generated v2 HFR Baseline (%)", gen_hfr_base, 4.99),
        ("Generated v2 HFR CMF (%)", gen_hfr_cmf, 2.50),
        ("Generated v2 HFR PACMAN (%)", gen_hfr_pac, 1.49),
    ]:
        if abs(got - expected) > 0.05:
            print(f"GENERATED SCENARIO MISMATCH {label}: got={got:.4f}, expected={expected:.4f}", file=sys.stderr)
            failures += 1

    expected_figures = [
        "Fig2a_PingPongRate.pdf",
        "Fig2b_HandoverFailureRate.pdf",
        "Fig2c_PacketLoss.pdf",
        "Fig2d_UserSatisfaction.pdf",
        "Fig3_Efficiency_vs_SINR.pdf",
    ]
    for fname in expected_figures:
        fpath = args.figures_dir / fname
        if not fpath.exists() or fpath.stat().st_size == 0:
            print(f"MISSING FIGURE: {fpath}", file=sys.stderr)
            failures += 1

    if failures:
        print(f"\nVERIFICATION FAILED: {failures} check(s) failed.", file=sys.stderr)
        return 1

    print("\nALL 26 PAPER METRICS AND 5 FIGURES VERIFIED SUCCESSFULLY.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
