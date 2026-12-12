"""Serve the live dashboard and replay append-only run files."""
from dataclasses import dataclass, field
from decimal import Decimal
from pathlib import Path

import asyncio
from fastapi import FastAPI, WebSocket, WebSocketDisconnect
from fastapi.responses import FileResponse

from ..analyze import MAX_FRAME, Session, decode
from ..slo import evaluate, load_policy


@dataclass
class RunReader:
    session: Session = field(default_factory=Session)
    offset: int = 0
    error: str = ""

    def updates(self, path):
        if self.error:
            return
        try:
            with path.open("rb") as stream:
                stream.seek(self.offset)
                while line := stream.readline(MAX_FRAME + 1):
                    if len(line) <= MAX_FRAME and not line.endswith(b"\n"):
                        break
                    frame = decode(line)
                    self.session.accept(frame)
                    self.offset = stream.tell()
                    yield frame
        except (OSError, ValueError, RecursionError) as exc:
            self.error = str(exc)

    def summary(self, path, policy_path):
        state = self.session
        terminal = state.terminal
        verdict = None
        message = self.error or terminal.get("message", "")
        status = "error" if message or terminal.get("type") == "error" else terminal.get("reason", "running")
        if status == "completed":
            try:
                limits = evaluate(state.start, state.completed(), load_policy(policy_path))
                passed = all(limit.passed for limit in limits)
                verdict = {
                    "passed": passed,
                    "label": "PASS" if passed else "FAIL",
                    "limits": [
                        {"metric": limit.metric, "observed": limit.observed,
                         "ceiling": str(limit.ceiling) if isinstance(limit.ceiling, Decimal) else limit.ceiling,
                         "passed": limit.passed} for limit in limits
                    ],
                }
            except (OSError, ValueError) as exc:
                message = str(exc)
        return {"id": path.name, "os": state.hello.get("os", "unknown"),
                "arch": state.hello.get("arch", ""), "test": state.start.get("test", "unknown"),
                "hello": state.hello, "start": state.start, "terminal": terminal or None,
                "status": status, "message": message, "verdict": verdict}


def create_app(runs_dir: str | Path) -> FastAPI:
    root = Path(runs_dir)
    root.mkdir(parents=True, exist_ok=True)
    app = FastAPI(title="QNX Timing Lab")
    readers = {}

    @app.get("/", include_in_schema=False)
    async def index():
        return FileResponse(Path(__file__).parent / "static" / "index.html")

    @app.get("/api/runs")
    async def list_runs():
        items = []
        policy_path = root.parent / "slo" / "default.yaml"
        paths = sorted(root.glob("*.jsonl"), reverse=True)
        for path in readers.keys() - set(paths):
            del readers[path]
        for path in paths:
            reader = readers.setdefault(path, RunReader())
            for _ in reader.updates(path):
                pass
            items.append(reader.summary(path, policy_path if policy_path.exists() else None))
        return items

    @app.websocket("/ws")
    async def live(socket: WebSocket):
        await socket.accept()
        streams = {}
        try:
            while True:
                for path in sorted(root.glob("*.jsonl")):
                    reader = streams.setdefault(path, RunReader())
                    for frame in reader.updates(path):
                        await socket.send_json({"kind": "frame", "run_id": path.name, "frame": frame})
                try:
                    event = await asyncio.wait_for(socket.receive(), timeout=0.2)
                    if event["type"] == "websocket.disconnect":
                        break
                except asyncio.TimeoutError:
                    pass
        except WebSocketDisconnect:
            pass

    return app
