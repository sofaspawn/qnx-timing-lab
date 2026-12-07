#!/bin/sh
# Run with the Python environment containing qtl active.
set -eu
cd "$(dirname "$0")/.."
exec python3 scripts/validate_target.py qnx "${1:-localhost:7878}"
