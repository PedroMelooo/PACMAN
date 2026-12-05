#!/usr/bin/env bash
set -euo pipefail

SIM_ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
REPO_ROOT="$(cd -- "$SIM_ROOT/.." && pwd)"
THIRD_PARTY="$SIM_ROOT/third_party"
ORAN_PREFIX="${ORAN_PREFIX:-$SIM_ROOT/.local}"
PYTHON="${PYTHON:-$REPO_ROOT/.venv/bin/python}"
CC="${CC:-gcc-12}"
CXX="${CXX:-g++-12}"
JOBS="${JOBS:-2}"

if [[ ! -x "$PYTHON" ]]; then
  PYTHON="$(command -v python3)"
fi

COMPONENT="${1:-all}"
case "$COMPONENT" in
  all|e2sim|flexric|ns3) ;;
  *) echo "Usage: $0 [all|e2sim|flexric|ns3]" >&2; exit 2 ;;
esac

if [[ ! -d "$THIRD_PARTY/ns-O-RAN-flexric" || ! -d "$THIRD_PARTY/flexric" ]]; then
  echo "Run simulator/scripts/fetch_and_patch.sh first." >&2
  exit 1
fi

mkdir -p "$ORAN_PREFIX"

if [[ "$COMPONENT" == all || "$COMPONENT" == e2sim ]]; then
  E2="$THIRD_PARTY/ns-O-RAN-flexric/e2sim-kpmv3/e2sim"
  cmake -S "$E2" -B "$E2/build" -DDEV_PKG=ON -DLOG_LEVEL=0 \
    -DCMAKE_INSTALL_PREFIX="$ORAN_PREFIX" -DCMAKE_INSTALL_LIBDIR=lib \
    -DCMAKE_C_COMPILER="$CC" -DCMAKE_CXX_COMPILER="$CXX"
  cmake --build "$E2/build" -j "$JOBS"
  cmake --install "$E2/build"
fi

if [[ "$COMPONENT" == all || "$COMPONENT" == flexric ]]; then
  FLEXRIC_DIR="$THIRD_PARTY/flexric"
  cmake -S "$FLEXRIC_DIR" -B "$FLEXRIC_DIR/build" \
    -DCMAKE_INSTALL_PREFIX="$ORAN_PREFIX" -DCMAKE_C_COMPILER="$CC" -DCMAKE_CXX_COMPILER="$CXX" \
    -DE2AP_VERSION=E2AP_V1 -DKPM_VERSION=KPM_V3_00 -DXAPP_MULTILANGUAGE=ON \
    -DPython3_EXECUTABLE="$PYTHON"
  cmake --build "$FLEXRIC_DIR/build" -j "$JOBS" --target \
    nearRT-RIC xapp_ns3_smoke xapp_sdk mac_sm rlc_sm pdcp_sm slice_sm tc_sm gtp_sm kpm_sm rc_sm
  cmake --install "$FLEXRIC_DIR/build"
fi

if [[ "$COMPONENT" == all || "$COMPONENT" == ns3 ]]; then
  NS3_DIR="$THIRD_PARTY/ns-O-RAN-flexric/mmwave-LENA-oran"
  cd "$NS3_DIR"
  CC="$CC" CXX="$CXX" ./ns3 configure --disable-examples --disable-tests \
    --enable-modules=nr,mmwave,oran-interface,lte,energy \
    -- -DCMAKE_PREFIX_PATH="$ORAN_PREFIX"
  ./ns3 build scratch/scenario-hexagonal-real scratch/scenario-hexagonal-19bs -j "$JOBS"
fi
