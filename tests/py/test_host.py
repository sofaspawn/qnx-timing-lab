import json

import pytest

from fake_agent import HELLO, START, agent, frames, line
from qtl.cli import main
from qtl.store import replay


def save(tmp_path, messages):
    path = tmp_path / "fixture.jsonl"
    path.write_bytes(b"".join(line(f) for f in messages))
    return path


def test_live_record_check_report(tmp_path):
    with agent() as target:
        assert main(["run", "--target", target, "--duration-s", "1", "--runs-dir", str(tmp_path)]) == 0
    path, = tmp_path.glob("*.jsonl")
    session = replay(path)
    assert session.start == START and session.terminal == frames()[1]
    assert main(["check", str(path)]) == 0
    output = tmp_path / "certificate.html"
    assert main(["report", str(path), "--output", str(output)]) == 0
    html = output.read_text()
    assert "<svg" in html and "Timing certificate · PASS" in html and "synthetic" in html


def test_inclusive_slo_and_baseline(tmp_path):
    path = save(tmp_path, [HELLO, START, *frames()])
    policy = tmp_path / "slo.yaml"
    policy.write_text("version: 1\ntolerance_pct: 12.5\ntests: {jitter: {p999: 18}}\n")
    baseline = tmp_path / "baseline.json"

    def check(base, start=START):
        baseline.write_text(json.dumps({"start": start, "p999": base}))
        return main(["check", str(path), "--slo", str(policy), "--baseline", str(baseline)])

    assert check(16) == 0
    assert check(15) == 1
    assert check(16, dict(START, stress=2)) == 2
    policy.write_text("version: 1\ntests: {jitter: {p99: 17}}\n")
    assert check(20) == 1


@pytest.mark.parametrize("variant", ["partial", "interrupted", "empty", "error", "duplicate",
                                     "aggregate", "rank", "sequence", "trailing", "encoding"])
def test_invalid_runs(tmp_path, variant):
    window, result = frames()
    messages = [HELLO, START, window, result]
    if variant == "partial":
        messages.pop()
    elif variant == "interrupted":
        messages.insert(3, {"type": "stop"})
        result["reason"] = "stopped"
    elif variant == "error":
        messages[-1] = {"type": "error", "code": "platform", "message": "FIFO unavailable"}
    elif variant == "aggregate":
        result["misses"] += 1
    elif variant == "rank":
        window["p999"] = 16
    elif variant == "sequence":
        window["seq"] += 1
    elif variant == "trailing":
        messages.append(result)
    elif variant == "empty":
        for frame in (window, result):
            frame.update(count=0, buckets=[], min=None, max=None, p50=None, p99=None, p999=None, p9999=None)
    path = save(tmp_path, messages)
    if variant == "duplicate":
        path.write_bytes(path.read_bytes().replace(b'"seq": 0', b'"seq": 0,"seq": 0'))
    elif variant == "encoding":
        path.write_bytes(path.read_bytes().replace(b"synthetic", b"\xff"))
    assert main(["check", str(path)]) == 2


def test_failed_live_run_preserves_agent_diagnostic(tmp_path):
    with agent(lambda _: [{"type": "error", "code": "platform", "message": "FIFO unavailable"}]) as target:
        assert main(["run", "--target", target, "--duration-s", "1", "--runs-dir", str(tmp_path)]) == 2
    path, = tmp_path.glob("*.jsonl")
    assert json.loads(path.read_bytes().splitlines()[-1])["code"] == "platform"


def test_report_escapes_wire_text(tmp_path):
    path = save(tmp_path, [dict(HELLO, version="<script>alert(1)</script>"), START, *frames()])
    out = tmp_path / "report.html"
    assert main(["report", str(path), "--output", str(out)]) == 0
    assert "&lt;script&gt;" in out.read_text()
