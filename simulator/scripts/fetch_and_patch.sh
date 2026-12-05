#!/usr/bin/env bash
set -euo pipefail

SIM_ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
THIRD_PARTY="$SIM_ROOT/third_party"
mkdir -p "$THIRD_PARTY"

if [[ ! -d "$THIRD_PARTY/ns-O-RAN-flexric/.git" ]]; then
  git clone --recurse-submodules https://github.com/Orange-OpenSource/ns-O-RAN-flexric.git "$THIRD_PARTY/ns-O-RAN-flexric"
  git -C "$THIRD_PARTY/ns-O-RAN-flexric" checkout 4930827e126ddf5487d7e85326f5000d33db0eb1
  git -C "$THIRD_PARTY/ns-O-RAN-flexric" submodule update --init --recursive
fi

if [[ ! -d "$THIRD_PARTY/flexric/.git" ]]; then
  git clone https://gitlab.eurecom.fr/mosaic5g/flexric.git "$THIRD_PARTY/flexric"
  git -C "$THIRD_PARTY/flexric" checkout 307e1d0a5c26751c9e5595805b668a4f91d09550
fi

MMWAVE_DIR="$THIRD_PARTY/ns-O-RAN-flexric/mmwave-LENA-oran"
ORAN_IF_DIR="$MMWAVE_DIR/contrib/oran-interface"
FLEXRIC_DIR="$THIRD_PARTY/flexric"

if git -C "$MMWAVE_DIR" apply --check "$SIM_ROOT/patches/mmwave-LENA-oran.patch" 2>/dev/null; then
  git -C "$MMWAVE_DIR" apply "$SIM_ROOT/patches/mmwave-LENA-oran.patch"
fi

if git -C "$ORAN_IF_DIR" apply --check "$SIM_ROOT/patches/oran-interface.patch" 2>/dev/null; then
  git -C "$ORAN_IF_DIR" apply "$SIM_ROOT/patches/oran-interface.patch"
fi

if git -C "$FLEXRIC_DIR" apply --check "$SIM_ROOT/patches/flexric.patch" 2>/dev/null; then
  git -C "$FLEXRIC_DIR" apply "$SIM_ROOT/patches/flexric.patch"
fi

cp "$SIM_ROOT/scratch/scenario-hexagonal-real.cc" \
   "$SIM_ROOT/scratch/scenario-hexagonal-19bs.cc" \
   "$SIM_ROOT/scratch/ppo-policy-export.h" \
   "$MMWAVE_DIR/scratch/"

cp "$SIM_ROOT/flexric/my_monitor.c" \
   "$SIM_ROOT/flexric/xapp_ns3_smoke.c" \
   "$FLEXRIC_DIR/examples/xApp/c/monitor/"

echo "Upstream repositories fetched, patched, and PACMAN files copied into $THIRD_PARTY"
