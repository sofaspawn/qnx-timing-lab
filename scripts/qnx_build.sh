#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
: "${QNX_TARGET:?Source the QNX SDP 8.0 environment first}"
exec make "qnx-${1:-x86_64}"
