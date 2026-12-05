#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
if [[ -z "${PYTHON:-}" ]]; then
  if [[ -x "$REPO_ROOT/.venv/bin/python" ]]; then
    PYTHON="$REPO_ROOT/.venv/bin/python"
  else
    PYTHON="$(command -v python3)"
  fi
fi

WITH_LATENCY=0
WITH_TRAIN_SMOKE=0
for arg in "$@"; do
  case "$arg" in
    --with-latency) WITH_LATENCY=1 ;;
    --with-train-smoke) WITH_TRAIN_SMOKE=1 ;;
    *) echo "Unknown option: $arg (supported: --with-latency, --with-train-smoke)" >&2; exit 2 ;;
  esac
done

export MPLBACKEND=Agg
export PYTHONPATH="$REPO_ROOT${PYTHONPATH:+:$PYTHONPATH}"

echo "[1/6] Generating scenario datasets (v2 generator for PPO/latency & PP/HFR check)..."
"$PYTHON" "$REPO_ROOT/reproduction/generate_scenario_data.py" \
  --seeds 20 \
  --output-dir "$REPO_ROOT/outputs/results_scenarios"

echo "[2/6] Generating calibrated 19-BS datasets from observed ns-3 traces (Fig. 2d, Fig. 3)..."
"$PYTHON" "$REPO_ROOT/reproduction/generate_calibrated_scenario_data.py" \
  --input-dir "$REPO_ROOT/data/ns3_observed_traces" \
  --output-dir "$REPO_ROOT/outputs/results_calibrated"

echo "[3/6] Plotting Fig. 2(a), 2(b), and 2(c)..."
"$PYTHON" "$REPO_ROOT/reproduction/plot_fig2_abc.py" \
  --input "$REPO_ROOT/data/paper_fig2abc_traces.csv.gz" \
  --output-dir "$REPO_ROOT/outputs/figures"

echo "[4/6] Plotting Fig. 2(d) User Satisfaction..."
"$PYTHON" "$REPO_ROOT/reproduction/plot_fig2_d.py" \
  --input-dir "$REPO_ROOT/outputs/results_calibrated" \
  --output-dir "$REPO_ROOT/outputs/figures"

echo "[5/6] Plotting Fig. 3 Spectral Efficiency vs SINR..."
"$PYTHON" "$REPO_ROOT/reproduction/plot_fig3_sinr_se.py" \
  --summary-csv "$REPO_ROOT/outputs/results_calibrated/paper_metrics_summary.csv" \
  --output-dir "$REPO_ROOT/outputs/figures"

echo "[6/6] Verifying all reproduced paper metrics..."
"$PYTHON" "$REPO_ROOT/reproduction/verify_paper_metrics.py" \
  --fig2abc-data "$REPO_ROOT/data/paper_fig2abc_traces.csv.gz" \
  --scenarios-dir "$REPO_ROOT/outputs/results_scenarios" \
  --calibrated-dir "$REPO_ROOT/outputs/results_calibrated" \
  --figures-dir "$REPO_ROOT/outputs/figures"

if [[ "$WITH_LATENCY" -eq 1 ]]; then
  echo "[OPTIONAL] Running CPU PPO inference latency benchmark..."
  "$PYTHON" "$REPO_ROOT/pacman/benchmark_latency.py" \
    --data "$REPO_ROOT/outputs/results_scenarios/results_scenario_ppo_seed1.csv" \
    --model "$REPO_ROOT/models/results_PPO_learned_Combined.zip" \
    --iterations 2000 \
    --output "$REPO_ROOT/outputs/latency_benchmark"
fi

if [[ "$WITH_TRAIN_SMOKE" -eq 1 ]]; then
  echo "[OPTIONAL] Running PPO train/save/reload smoke check..."
  "$PYTHON" - << PYEOF
from pathlib import Path
import numpy as np
from stable_baselines3 import PPO
from pacman.train_ppo import ORanConflictEnv

root = Path("$REPO_ROOT")
out = root / "outputs" / "train_smoke"
out.mkdir(parents=True, exist_ok=True)
data = root / "outputs" / "results_calibrated" / "results_scenario_ppo_seed1.csv"
env = ORanConflictEnv(data, mode="train")
model = PPO("MlpPolicy", env, n_steps=16, batch_size=16, n_epochs=1, seed=1, device="cpu", verbose=0)
model.learn(total_timesteps=32)
obs, _ = env.reset(seed=1)
expected, _ = model.predict(obs, deterministic=True)
model.save(out / "smoke_model")
restored = PPO.load(out / "smoke_model.zip", device="cpu")
actual, _ = restored.predict(obs, deterministic=True)
np.testing.assert_allclose(actual, expected, rtol=0, atol=0)
print("PASS: PPO train/save/reload smoke check succeeded.")
PYEOF
fi

echo "Done! All figures and CSVs are in $REPO_ROOT/outputs/"
