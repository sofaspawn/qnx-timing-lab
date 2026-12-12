"""qtl command line entry point."""
import argparse
from pathlib import Path
import sys

from .analyze import TESTS, validate_start
from .client import collect, endpoint
from .compare import comparison
from .report import certificate
from .slo import evaluate, load_baseline, load_policy
from .store import new_log, replay


def parser():
    p = argparse.ArgumentParser(prog="qtl")
    cmds = p.add_subparsers(dest="command", required=True)
    run = cmds.add_parser("run", help="stream and record a target measurement")
    run.add_argument("--target", required=True, metavar="HOST[:PORT]")
    run.add_argument("--test", choices=TESTS, default="jitter")
    run.add_argument("--period-us", type=int, default=1000)
    run.add_argument("--priority", type=int, default=50)
    run.add_argument("--stress", type=int, default=0)
    run.add_argument("--duration-s", type=int, default=30)
    run.add_argument("--pi", choices=("on", "off"))
    run.add_argument("--runs-dir", type=Path, default=Path("runs"))
    for name in ("check", "report"):
        cmd = cmds.add_parser(name, help=f"{name} a completed measurement")
        cmd.add_argument("run", type=Path)
        cmd.add_argument("--slo", type=Path, help="policy YAML (default: packaged example)")
        cmd.add_argument("--baseline", type=Path)
        if name == "report":
            cmd.add_argument("--output", type=Path, required=True)
            cmd.add_argument("--agent-commit", metavar="SHA", help="agent Git commit from build records")
    compare = cmds.add_parser("compare", help="compare matched runs against the first run")
    compare.add_argument("files", nargs="+", metavar="FILE",
                         help="two or more completed runs, or globs expanded in sorted order")
    export = cmds.add_parser("export", help="export completed runs to an offline dashboard")
    export.add_argument("runs", nargs="+", type=Path)
    export.add_argument("--output", type=Path, required=True)
    export.add_argument("--slo", type=Path, help="policy YAML (default: packaged example)")
    kit = cmds.add_parser("qnx-kit", help="package QNX 8.0 agent sources from a QTL checkout")
    kit.add_argument("--source", type=Path, default=Path("."))
    kit.add_argument("--arch", choices=("x86_64", "aarch64"), default="x86_64")
    kit.add_argument("--output", required=True, type=Path)
    serve = cmds.add_parser("serve", help="open the live and replay dashboard server")
    serve.add_argument("--runs-dir", type=Path, default=Path("runs"))
    serve.add_argument("--host", default="127.0.0.1")
    serve.add_argument("--port", type=int, default=8000)
    return p


def display(frame):
    kind = frame["type"]
    if kind == "hello":
        print(f"{frame['os']} {frame['version']} {frame['arch']} · PREEMPT_RT {frame['preempt_rt']}", flush=True)
    elif kind in ("window", "result"):
        print(f"{kind} {frame['test']} samples={frame['count']} p99={frame['p99']} ns "
              f"max={frame['max']} ns misses={frame['misses']}", flush=True)


def main(argv=None):
    args = parser().parse_args(argv)
    try:
        if args.command == "qnx-kit":
            from .kit import package
            package(args.source, args.arch, args.output)
            return 0
        if args.command == "serve":
            import uvicorn
            from .server.app import create_app
            uvicorn.run(create_app(args.runs_dir), host=args.host, port=args.port)
            return 0
        if args.command == "run":
            start = {k: getattr(args, k) for k in ("test", "period_us", "priority", "stress", "duration_s")}
            start["type"] = "start"
            if args.pi is not None or args.test == "inversion":
                start["pi"] = args.pi or "on"
            validate_start(start)
            endpoint(args.target)
            with new_log(args.runs_dir) as stream:
                print(stream.name, file=sys.stderr, flush=True)
                collect(args.target, start, stream, display)
            return 0
        if args.command == "compare":
            print(comparison(args.files))
            return 0
        if args.command == "export":
            from .snapshot import export
            export(args.runs, args.output, args.slo)
            print(args.output)
            return 0
        session = replay(args.run)
        checks = evaluate(session.start, session.terminal, load_policy(args.slo), load_baseline(args.baseline))
        if args.command == "report":
            if args.output.resolve() == args.run.resolve():
                raise ValueError("choose a report path distinct from the source run")
            html = certificate(session, checks, args.run, args.agent_commit)
            args.output.write_text(html, encoding="utf-8")
            print(args.output)
        else:
            for limit in checks:
                print(f"{'PASS' if limit.passed else 'FAIL'} {limit.metric} "
                      f"{limit.observed} ns (limit {limit.ceiling} ns)")
        return int(any(not limit.passed for limit in checks))
    except (ValueError, OSError, RecursionError, KeyboardInterrupt) as exc:
        print(f"qtl: {exc or 'interrupted'}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
