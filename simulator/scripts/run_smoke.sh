#!/usr/bin/env bash
set -euo pipefail

SIM_ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
REPO_ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && cd .. && pwd)"
NS3_DIR="$SIM_ROOT/third_party/ns-O-RAN-flexric/mmwave-LENA-oran"
ORAN_PREFIX="${ORAN_PREFIX:-$SIM_ROOT/.local}"
OUTPUT_DIR="${OUTPUT_DIR:-$REPO_ROOT/outputs/sim_smoke_$(date -u +%Y%m%dT%H%M%SZ)}"

export LD_LIBRARY_PATH="$ORAN_PREFIX/lib:$ORAN_PREFIX/lib64:${LD_LIBRARY_PATH:-}"
mkdir -p "$OUTPUT_DIR"

cd "$NS3_DIR"
for mode in baseline cmf_heuristic ppo online_ppo; do
  echo "Running 3s smoke simulation for mode=$mode..."
  ./ns3 run "scratch/scenario-hexagonal-real --simTime=3 --numBs=3 --numUe=1 --seed=1 --ueSpeed=30 --scenarioMode=$mode --e2lteEnabled=false --e2nrEnabled=false --enableTraces=false --outputDir=$OUTPUT_DIR"
done

echo "Smoke simulation outputs saved in $OUTPUT_DIR"
