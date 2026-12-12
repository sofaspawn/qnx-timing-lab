"""Render a printable single-file timing certificate."""
from datetime import datetime, timezone
from html import escape
from pathlib import Path
import re

from .analyze import RANKS


def table(headers, rows):
    headings = "".join(f"<th>{escape(h)}</th>" for h in headers)
    body = "".join("<tr>" + "".join(f"<td>{escape(str(v))}</td>" for v in row) + "</tr>"
                   for row in rows)
    return f"<table><thead><tr>{headings}</tr></thead><tbody>{body}</tbody></table>"


def distribution(result):
    bins = result["buckets"]
    scale = max(n for _, n in bins)
    width = 560 / len(bins)
    bars = []
    for i, (upper, count) in enumerate(bins):
        height = 80 * count / scale
        bars.append(f'<rect x="{i * width:.2f}" y="{80 - height:.2f}" width="{width:.2f}" '
                    f'height="{height:.2f}"><title>≤ {upper} ns · {count} samples</title></rect>')
    return (f'<svg viewBox="0 0 560 84" role="img" aria-label="Histogram of occupied latency buckets">'
            f'{"".join(bars)}</svg><small>Occupied bucket upper bounds · {bins[0][0]:,} to '
            f'{bins[-1][0]:,} ns · tallest bar {scale:,} samples</small>')


def certificate(session, checks, source, agent_commit=None):
    revision = "unknown (not recorded in protocol v1)"
    if agent_commit is not None:
        if not re.fullmatch(r"[a-fA-F0-9]{7,40}|[a-fA-F0-9]{64}", agent_commit):
            raise ValueError("--agent-commit requires a Git commit hash (7–40 or 64 hex digits)")
        revision = f"{agent_commit} (operator supplied)"
    target, start, result = session.hello, session.start, session.completed()
    verdict = "PASS" if all(limit.passed for limit in checks) else "FAIL"
    settings = " · ".join(f"{k} {start[k]}" for k in
                          ("priority", "period_us", "stress", "duration_s", "pi") if k in start)
    generated = datetime.now(timezone.utc).isoformat(timespec="seconds")
    system = " · ".join(str(target[k]) for k in ("os", "version", "arch"))
    stats = table(["min", *RANKS, "max"], [[result[k] for k in ("min", *RANKS, "max")]])
    limits = table(["Metric", "Observed (ns)", "Ceiling (ns)", "Verdict"],
                   [(c.metric, c.observed, c.ceiling, "PASS" if c.passed else "FAIL") for c in checks])
    return f"""<!doctype html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>QTL timing certificate</title>
<style>
*{{box-sizing:border-box}}body{{font:16px/1.45 system-ui,sans-serif;color:#162733;margin:2rem auto;
max-width:780px;padding:0 1rem}}header{{border-bottom:3px solid #286966}}h1{{margin:.2em 0}}
h2{{font-size:1.1rem;margin:1.3em 0 .35em}}small,footer{{color:#445460}}svg{{width:100%;height:100px;
fill:#286966}}table{{border-collapse:collapse;width:100%}}td,th{{padding:.45em;text-align:left;
border-bottom:1px solid #bac7ce;font-variant-numeric:tabular-nums}}footer{{margin-top:1.4em;
overflow-wrap:anywhere}}@media print{{body{{margin:0 auto;font-size:11pt}}}} </style>
<header><small>QNX Timing Lab</small><h1>Timing certificate · {verdict}</h1></header>
<h2>{escape(start['test'].title())} on {escape(system)}</h2>
<p>{escape(settings)}<br>PREEMPT_RT {escape(target['preempt_rt'])} · clock {target['clock_hz']:,} Hz</p>
<p>{result['count']:,} samples · {result['windows']:,} windows · {result['misses']:,} misses ·
{result['elapsed_ns'] / 1e9:.3f} s elapsed</p>
<h2>Latency distribution (ns)</h2>{stats}{distribution(result)}
<h2>Service-level objective</h2>{limits}
<footer>Source {escape(Path(source).name)}<br>Agent commit {revision}
<br>Certificate generated {generated}</footer></html>"""
