# Optional ns-3 / FlexRIC Simulator Layer

You do **not** need to compile this directory to reproduce the paper figures and metrics (`bash scripts/reproduce_paper.sh` runs purely in Python using `data/ns3_observed_traces/`).

This directory is provided for researchers who want to compile and run the full C++ ns-3 / O-RAN / FlexRIC stack on Ubuntu 24.04 (or Windows WSL2 with Ubuntu 24.04) without bloating the Git repository with 192 MB of upstream code.

## Contents

- `scratch/scenario-hexagonal-real.cc`: Packet-level ns-3 scenario integrating `ppo-policy-export.h` (modes: `baseline`, `cmf_heuristic`, `ppo`, `online_ppo`).
- `scratch/scenario-hexagonal-19bs.cc`: Analytical 19-BS / 285-UE prototype scenario.
- `scratch/ppo-policy-export.h`: Exported C++ MLP policy (3 normalized inputs: `load`, `pingPong`, `conflictSeverity`).
- `flexric/`: Custom C monitor xApps (`my_monitor.c`, `xapp_ns3_smoke.c`).
- `patches/`: Minimal diffs and pinned upstream commits (`upstream.json`).

## Clean Build & Smoke Run (Ubuntu 24.04 / WSL2)

```bash
bash simulator/scripts/install_system.sh
bash simulator/scripts/fetch_and_patch.sh
bash simulator/scripts/build_simulator.sh all
bash simulator/scripts/run_smoke.sh
```
