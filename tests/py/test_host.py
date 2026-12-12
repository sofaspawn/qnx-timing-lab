import json

import pytest

from fake_agent import HELLO, START, agent, frames, line
from qtl.analyze import upper_bound
from qtl.cli import main
from qtl.store import replay


def save(tmp_path, messages, name="fixture"):
    path = tmp_path / f"{name}.jsonl"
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


def test_report_agent_revision(tmp_path):
    path = save(tmp_path, [HELLO, START, *frames()])
    out = tmp_path / "report.html"
    args = ["report", str(path), "--output", str(out)]
    assert main(args) == 0
    assert "Agent commit unknown" in out.read_text()
    assert main([*args, "--agent-commit", "abc1234"]) == 0
    assert "Agent commit abc1234 (operator supplied)" in out.read_text()
    assert main([*args, "--agent-commit", "<script>"]) == 2


def save_run(directory, name, start=START, hello=HELLO, value=18):
    messages = frames(start["test"])
    for frame in messages:
        frame.update(min=value, max=value, p50=value, p99=value, p999=value, p9999=value,
                     buckets=[[upper_bound(value), 2]])
    return save(directory, [hello, start, *messages], name)


def test_compare_mixed_globs(tmp_path, capsys):
    qnx = dict(HELLO, os="qnx", preempt_rt="na")
    for target in (qnx, HELLO):
        for mode in ("on", "off"):
            start = dict(START, test="inversion", pi=mode)
            save_run(tmp_path, target["os"] + mode, start, target)
        save_run(tmp_path, target["os"], START, target, 9 if target is HELLO else 18)
    assert main(["compare", str(tmp_path / "qnx*"), str(tmp_path / "linux*")]) == 0
    text = capsys.readouterr().out
    assert "inversion PI=on" in text and "inversion PI=off" in text
    assert "qnx synthetic · kernel synthetic · PREEMPT_RT na" in text
    assert "stress=0" in text and "p999" in text and "-9  -50.00%" in text
    assert main(["compare", str(tmp_path / "qnxon.jsonl"), str(tmp_path / "linuxoff.jsonl")]) == 2


def test_compare_pi_and_zero_reference(tmp_path, capsys):
    start = dict(START, test="inversion")
    save_run(tmp_path, "a", dict(start, pi="off"), value=0)
    save_run(tmp_path, "b", dict(start, pi="on"))
    assert main(["compare", str(tmp_path / "*.jsonl")]) == 0
    text = capsys.readouterr().out
    assert "off" in text and "on" in text and "+18" in text and "n/a" in text


@pytest.mark.parametrize("key", ["stress", "duration_s", "period_us", "priority"])
def test_compare_requires_matched_runs(tmp_path, capsys, key):
    first = save_run(tmp_path, "a")
    second = save_run(tmp_path, "b", dict(START, **{key: START[key] + 1}))
    assert main(["compare", str(first), str(second)]) == 2
    assert f"incompatible {key}" in capsys.readouterr().err
    assert main(["compare", str(first)]) == 2
    assert main(["compare", str(first), str(tmp_path / "missing*")]) == 2
