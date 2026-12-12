"""Capture all four measurement configurations, then publish verified target logs."""
import argparse
import socket
import subprocess
import sys
import time
from datetime import datetime, timezone
from pathlib import Path
from tempfile import TemporaryDirectory

from qtl.analyze import MAX_FRAME, Session, decode
from qtl.client import endpoint
from qtl.store import replay


def verify_target(info, os_name):
    if info["os"] != os_name or (os_name == "qnx" and not info["version"].startswith("8.")):
        raise ValueError(f"unexpected target {info['os']} {info['version']}")


def wait_for_agent(target, os_name, seconds):
    address = endpoint(target)
    deadline = time.monotonic() + seconds
    while True:
        try:
            with socket.create_connection(address, timeout=2) as conn, conn.makefile("rb") as stream:
                line = stream.readline(MAX_FRAME + 1)
                if not line:
                    raise ConnectionError("agent closed before hello")
                session = Session()
                session.accept(decode(line))
                if not session.hello:
                    raise ValueError("expected agent hello")
                verify_target(session.hello, os_name)
                return
        except OSError as exc:
            if time.monotonic() >= deadline:
                raise TimeoutError(f"no agent hello from {target}: {exc}") from exc
            time.sleep(1)


def capture(os_name, target, duration, stress, dest):
    dest.mkdir(parents=True, exist_ok=True)
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")
    lines = []
    with TemporaryDirectory(dir=dest.parent) as tmp:
        staging = Path(tmp)
        for test, mode in [("jitter", None), ("ipc", None),
                           ("inversion", "off"), ("inversion", "on")]:
            label = test if mode is None else f"{test}-pi-{mode}"
            run_dir = staging / label
            cmd = ["qtl", "run", "--target", target, "--test", test,
                   "--duration-s", str(duration), "--stress", str(stress),
                   "--runs-dir", str(run_dir)]
            if mode:
                cmd.extend(["--pi", mode])
            subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
            run, = run_dir.glob("*.jsonl")
            session = replay(run)
            result = session.terminal
            info = session.hello
            verify_target(info, os_name)
            name = f"run-{stamp}-{label}.jsonl"
            run.rename(staging / name)
            lines.append(f"{name}  {info['os']} {info['version']} {info['arch']} "
                         f"preempt_rt={info['preempt_rt']} stress={stress} count={result['count']} "
                         f"p999_ns={result['p999']} max_ns={result['max']} misses={result['misses']}")
        for run in staging.glob("*.jsonl"):
            run.rename(dest / run.name)
        summary = staging / "summary.txt"
        summary.write_text("\n".join(lines) + "\n", encoding="utf8")
        summary.replace(dest / "summary.txt")
    print("\n".join(lines))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("os", choices=["linux", "qnx"])
    p.add_argument("target")
    p.add_argument("--duration-s", type=int, default=30)
    p.add_argument("--stress", type=int, default=1)
    p.add_argument("--wait-s", type=int, default=0, help="wait for a matching agent hello")
    p.add_argument("--out", type=Path)
    args = p.parse_args()
    try:
        if args.wait_s:
            wait_for_agent(args.target, args.os, args.wait_s)
        capture(args.os, args.target, args.duration_s, args.stress,
                args.out or Path("evidence") / args.os)
    except (ValueError, OSError, subprocess.CalledProcessError) as exc:
        sys.exit(str(exc))
