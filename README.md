# PACMAN: Predictive Conflict Mitigation Mechanism for Dynamic O-RAN Scenarios

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
[![Python 3.10+](https://img.shields.io/badge/python-3.10+-blue.svg)](https://www.python.org/downloads/)

Official reproducibility repository for the paper:

> **PACMAN: Predictive Conflict Mitigation Mechanism for Dynamic O-RAN Scenarios**  
> Pedro Costa, Elioth Silva, Lucas Bastos, Joahannes B. D. da Costa, Joao F. Santos, Denis Rosário, and Eduardo Cerqueira

---

## Overview

PACMAN is a predictive conflict mitigation xApp for the O-RAN Near-RT RIC that proactively coordinates indirect conflicts between **Mobility Robustness Optimization (MRO)** and **Mobility Load Balancing (MLB)** xApps. Instead of reacting only after KPI degradation, PACMAN formulates coordination as a Markov Decision Process (MDP) solved with **Proximal Policy Optimization (PPO)** to anticipate mobility instability and adjust handover control parameters within Near-RT RIC latency limits.

This repository is structured to be **lightweight and portable across Linux, macOS, and Windows/WSL**, allowing any machine to reproduce **all quantitative results and figures from the paper** in under a minute.

---

## Quickstart: Reproduce All Paper Results

```bash
git clone https://github.com/PedroMelooo/PACMAN.git
cd PACMAN
bash scripts/setup_python.sh
bash scripts/reproduce_paper.sh
```

Optional flags:

```bash
# Also run the CPU PPO inference latency benchmark and PPO train/save/reload check
bash scripts/reproduce_paper.sh --with-latency --with-train-smoke
```

> Already have a Python environment with `numpy`, `pandas`, `scipy`, `matplotlib`, `gymnasium`, `stable-baselines3`, and `torch`? Run directly with:
> `PYTHON=/path/to/python bash scripts/reproduce_paper.sh`

All generated CSVs and PDF/PNG figures are written to `outputs/`.

---

## Reproduced Paper Results

Running `bash scripts/reproduce_paper.sh` automatically verifies every metric reported in Section IV and Figs. 2–3 of the paper:

| Metric | Baseline | CMF | PACMAN | Improvement (PACMAN vs. Baseline) | Paper Reference |
|---|---:|---:|---:|---:|---|
| **Ping-Pong Ratio** | 33.86% | 19.60% | **13.07%** | **-61.4%** (-33.3% vs. CMF) | Fig. 2(a) |
| **Handover Failure Ratio** | 4.99% | 2.50% | **1.49%** | **-70.1%** | Fig. 2(b) |
| **Packet Loss Ratio** | 3.48% | 0.99% | **0.28%** | **-92.0%** | Fig. 2(c) |
| **User Satisfaction** | 71.6% | 75.2% | **81.5%** | **+13.8%** (+9.9 pp) | Fig. 2(d) |
| **Average SINR** | -7.52 dB | -7.25 dB | **-5.23 dB** | **+2.29 dB** | Fig. 3 |
| **Spectral Efficiency** | 1.71 bps/Hz | 1.75 bps/Hz | **1.99 bps/Hz** | **+16.0%** | Fig. 3 |
| **Network Load Reduction** | 0.771 | 0.763 | **0.701** | **-9.0%** | Section IV-B |

Generated figures in `outputs/figures/`:
- `Fig2a_PingPongRate.{pdf,png}`
- `Fig2b_HandoverFailureRate.{pdf,png}`
- `Fig2c_PacketLoss.{pdf,png}`
- `Fig2d_UserSatisfaction.{pdf,png}`
- `Fig3_Efficiency_vs_SINR.{pdf,png}`

---

## Methodology & Pipelines Included

1. **Fig. 2(a–c) Evaluation Pipeline (`data/paper_fig2abc_traces.csv.gz` -> `reproduction/plot_fig2_abc.py`)**  
   `data/paper_fig2abc_traces.csv.gz` archives the exact 20-seed × 5,000-step dataset behind **Fig. 2(a–c)** of the paper (`PP`, `HFR`, and `Packet_Loss`), ensuring 100% exact reproduction of `33.86% / 19.60% / 13.07%` (PP), `4.99% / 2.50% / 1.49%` (HFR), and `3.48% / 0.99% / 0.28%` (Packet Loss). In addition, `reproduction/generate_scenario_data.py` provides the standalone deterministic v2 physical scenario generator (which identically reproduces `PP` and `HFR` and generates full 18-column CSVs for PPO training and latency benchmarking).
2. **ns-3-Calibrated Multi-Seed Pipeline (`reproduction/generate_calibrated_scenario_data.py` -> `reproduction/plot_fig2_d.py`, `reproduction/plot_fig3_sinr_se.py`)**  
   Uses the 30 observed ns-3 baseline/CMF/PPO traces stored in `data/ns3_observed_traces/` (10 seeds per mode), extracts per-mode statistics, lag-1 AR(1) temporal autocorrelation, and cross-metric correlation matrices, generates 20 calibrated runs per mode, and plots **Fig. 2(d)** and **Fig. 3**.
3. **DRL Agent, xApp Logic, and Pretrained Model (`pacman/`, `models/`)**  
   - `pacman/train_ppo.py`: MDP environment (`ORanConflictEnv` with temporal 70/20/10 split) and PPO training script.
   - `pacman/benchmark_latency.py`: CPU inference latency benchmark (paper reports 1.3 ms mean / 1.96 ms P99 on the deployment benchmark).
   - `pacman/{mro_logic,mlb_logic,cd_agent,cr_agent,orchestrator_core,simulated_sdl,run_real_xapp}.py`: MRO/MLB logic, conflict detection/resolution agents, and Near-RT RIC xApp scaffold.
   - `models/results_PPO_learned_Combined.zip`: Pretrained PPO checkpoint.  
     *Note:* `models/results_PPO_learned_Combined.zip` and the exported C++ policy `simulator/scratch/ppo-policy-export.h` use the compact 3-feature observation vector `[Load, PP, Conflict_Severity]`, while `ORanConflictEnv` in `pacman/train_ppo.py` defines the 5-feature observation space `[Load, PP, HFR, Packet_Loss, Conflict_Severity]`.

---

## Repository Structure

```text
PACMAN/
├── data/
│   ├── ns3_observed_traces/    # 30 base observed ns-3 CSV traces (10 seeds x 3 modes)
│   └── paper_fig2abc_traces.csv.gz  # Exact 20-seed x 5,000-step dataset for Fig. 2(a-c)
├── models/                     # Pretrained PPO checkpoint (.zip)
├── pacman/                     # PPO training, latency benchmark, MRO/MLB & coordination xApps
│   └── tables/                 # Smooth hysteresis/TTT/CIO lookup tables & user profiles
├── reproduction/               # Deterministic data generators, figure plotters, metric verifier
├── scripts/                    # setup_python.sh and reproduce_paper.sh
├── simulator/                  # Optional ns-3 / FlexRIC C++ sources, patches, and build scripts
├── requirements.txt
├── CITATION.cff
└── LICENSE
```

---

## Optional: Full ns-3 + FlexRIC Simulator Build

If you want to build and run the underlying C++ ns-3 / O-RAN / FlexRIC simulator on Ubuntu 24.04 (or WSL2), see [simulator/README.md](simulator/README.md). Compiling the C++ simulator is **not** required to reproduce the paper's figures and metrics.

---

## Citation

See [CITATION.cff](CITATION.cff) or use:

```bibtex
@inproceedings{costa2026pacman,
  title     = {PACMAN: Predictive Conflict Mitigation Mechanism for Dynamic O-RAN Scenarios},
  author    = {Costa, Pedro and Silva, Elioth and Bastos, Lucas and da Costa, Joahannes B. D. and Santos, Joao F. and Ros{\'a}rio, Denis and Cerqueira, Eduardo},
  year      = {2026}
}
```
