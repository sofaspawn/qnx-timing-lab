# Replay a timing experiment

Use a Linux or macOS host with Python 3.10 or later. The recordings come from a [Linux KVM guest](../evidence/linux/CONTEXT.md). After installation the exercises work offline.

## 1. Install the host tool

```sh
git clone https://github.com/sofaspawn/qnx-timing-lab.git
cd qnx-timing-lab
python3 -m venv .venv
. .venv/bin/activate
python -m pip install .
```

## 2. Run the demo

```sh
scripts/demo_run.sh
```

Look for `Regression detected as expected`. The demo checks the original jitter reference, then halves a temporary copy. The same recording now fails the stricter comparison. The committed baseline stays intact.

The demo also creates a source kit for a QNX 8.0 runner. Inspect the exact x86-64 build command without an SDK.

```sh
unzip -o out/demo/qnx-x86_64.zip -d out/demo/kit
make -C out/demo/kit -n
```

Look for `qcc -Vgcc_ntox86_64` and `platform/qnx/platform_qnx.c`. This is a build preview only.

## 3. Inspect jitter

Open `out/demo/dashboard.html` in a browser and select jitter. Compare the p99 trace with the maximum. A single late wake-up can raise a window's maximum while barely moving its p99. The [full run](../evidence/linux/summary.txt) recorded two missed expirations.

## 4. Compare priority inheritance

```sh
qtl compare evidence/linux/*inversion*.jsonl
```

Find the `p999` column. The high-priority thread's 99.9th percentile wait was 294,911 ns with priority inheritance off and 45,055 ns with it on. Both runs used the same test settings. Host load was uncontrolled, so these values describe this pair of runs.

## 5. Check the original baseline

```sh
qtl check evidence/linux/*jitter*.jsonl --slo slo/default.yaml --baseline baselines/linux-stock.json
```

Expect two passes. The first tests the configured latency budget. The second checks the allowed change from the reference. This replay verifies the check against its source recording. A performance comparison requires a fresh run under matching conditions.

## 6. Share the results

```sh
qtl export evidence/linux/*.jsonl --output dashboard.html
qtl report evidence/linux/*jitter*.jsonl --output certificate.html --agent-commit 675d9088526ec4c5d1a94f93b8bfb01427d3ce56
```

Open either file locally. The dashboard includes all sessions. The certificate summarizes jitter and records the operator-supplied build revision from the target notes. For a fresh capture see the [Linux](../README.md#optional-live-run-on-linux) or [unverified QNX 8.0](../README.md#optional-build-and-validation-on-qnx-80) workflow.
