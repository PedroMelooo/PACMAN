#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
PYTHON_BIN="${PYTHON_BIN:-python3}"

"$PYTHON_BIN" -m venv "$REPO_ROOT/.venv"
PY="$REPO_ROOT/.venv/bin/python"

"$PY" -m pip install --upgrade pip
"$PY" -m pip install torch --index-url https://download.pytorch.org/whl/cpu
"$PY" -m pip install -r "$REPO_ROOT/requirements.txt"
"$PY" -m pip check

echo "Python environment ready at $REPO_ROOT/.venv"
