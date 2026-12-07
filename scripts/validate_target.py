"""Capture all four measurement configurations, then publish verified target logs."""
import argparse
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path
from tempfile import TemporaryDirectory

from qtl.analyze import Session, decode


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
            session = Session()
            with run.open("rb") as file:
                for line in file:
                    session.accept(decode(line))
            result = session.completed()
            info = session.hello
            if info["os"] != os_name or (os_name == "qnx" and not info["version"].startswith("8.")):
                raise ValueError(f"unexpected target {info['os']} {info['version']}")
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
    p.add_argument("--out", type=Path)
    args = p.parse_args()
    try:
        capture(args.os, args.target, args.duration_s, args.stress,
                args.out or Path("evidence") / args.os)
    except (ValueError, OSError, subprocess.CalledProcessError) as exc:
        sys.exit(str(exc))
