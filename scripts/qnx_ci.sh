#!/bin/sh
# Run in a trusted runner environment with the SDP and the host CLI active.
set -eu
cd "$(dirname "$0")/.."
: "${QTL_QNX_START:?Set the image rebuild and boot hook}"
: "${QTL_QNX_STOP:?Set the guest teardown hook}"
test -x "$QTL_QNX_START" && test -x "$QTL_QNX_STOP" || {
    echo "Both QNX hooks must be executable" >&2
    exit 1
}

scripts/qnx_build.sh x86_64
export QTL_AGENT_DIR="$PWD/out/qnx-x86_64"
trap '"$QTL_QNX_STOP" || exit 1' EXIT
trap 'exit 1' HUP INT TERM
"$QTL_QNX_START"
python3 scripts/validate_target.py qnx "${QTL_QNX_TARGET:-127.0.0.1:7878}" \
    --wait-s 90 --out "${1:-evidence/qnx}"
