#!/usr/bin/env bash
# Replay the recorded Linux suite. Never opens a target connection.
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ -x .venv/bin/qtl ]]; then export PATH="$PWD/.venv/bin:$PATH"; fi
out=out/demo
mkdir -p "$out"
qtl qnx-kit --output "$out/qnx-x86_64.zip"
baseline=baselines/linux-stock.json
jitter=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["source"])' "$baseline")
suite=${jitter%-jitter.jsonl}
qtl export "$suite"-*.jsonl --output "$out/dashboard.html"
qtl compare "$suite"-inversion-pi-{off,on}.jsonl
qtl check "$jitter" --baseline "$baseline"
qtl report "$jitter" --baseline "$baseline" --output "$out/certificate.html" \
  --agent-commit 675d9088526ec4c5d1a94f93b8bfb01427d3ce56
echo 'Deliberate regression test · temporary reference cut in half'
tmp=$(mktemp)
trap 'rm -f "$tmp"' EXIT
python3 - "$baseline" > "$tmp" <<'PY'
import json, sys
ref = json.load(open(sys.argv[1]))
ref["p999"] //= 2
print(json.dumps(ref))
PY
status=0
qtl check "$jitter" --baseline "$tmp" || status=$?
if [[ $status != 1 ]]; then
  echo "Expected regression exit 1, got $status" >&2
  exit 2
fi
echo "Regression detected as expected. Open $out/dashboard.html offline."
