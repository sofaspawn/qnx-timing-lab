"""Compare validated runs, preserving argument order within each test."""
from collections import defaultdict
from glob import glob
from pathlib import Path

from .analyze import RANKS, require
from .store import replay


def paths(patterns):
    for pattern in patterns:
        if Path(pattern).is_file():
            yield Path(pattern)
        else:
            matches = sorted(glob(pattern))
            require(matches, f"no files matched {pattern}")
            yield from map(Path, matches)


def identity(session):
    target = session.hello
    return tuple(target[k] for k in ("os", "arch", "version", "preempt_rt", "clock_hz"))


def render_group(label, runs):
    require(len(runs) >= 2, f"{label} requires at least two matched runs")
    first = runs[0][1]
    settings = ("period_us", "priority", "stress", "duration_s")
    lines = [label + " · " + " · ".join(f"{k}={first.start[k]}" for k in settings)]
    reference = first.terminal["p999"]
    metrics = ("count", "misses", "min", *RANKS, "max")
    rows = [("Run", "PI", *metrics, "Δp999", "Change")]
    for i, (path, session) in enumerate(runs, 1):
        for key in settings:
            require(session.start[key] == first.start[key],
                    f"{path}: incompatible {key} for {label} relative to {runs[0][0]}")
        os, arch, version, rt, clock = identity(session)
        lines.append(f"[{i}] {os} {arch} · kernel {version} · PREEMPT_RT {rt} · {clock} Hz · {path}")
        result = session.terminal
        delta = result["p999"] - reference
        pct = f"{100 * delta / reference:+.2f}%" if reference else "n/a"
        rows.append((f"[{i}]", session.start.get("pi", "-"), *(str(result[k]) for k in metrics),
                     f"{delta:+d}" if i > 1 else "-", pct if i > 1 else "ref"))
    lines.append("Latency in ns · p999 change relative to [1]")
    widths = [max(map(len, column)) for column in zip(*rows)]
    lines.extend("  ".join(value.rjust(w) for value, w in zip(row, widths)) for row in rows)
    return "\n".join(lines)


def comparison(patterns):
    tests = defaultdict(list)
    for path in paths(patterns):
        session = replay(path)
        tests[session.start["test"]].append((path, session))

    groups = defaultdict(list)
    for test, runs in tests.items():
        if test == "inversion" and len({identity(s) for _, s in runs}) > 1:
            for path, session in runs:
                groups[f"inversion PI={session.start['pi']}"].append((path, session))
        else:
            groups[test] = runs
    return "\n\n".join(render_group(label, runs) for label, runs in groups.items())
