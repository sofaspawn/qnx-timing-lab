import asyncio
from contextlib import closing
import json
import socket
import threading
import time
from urllib.request import urlopen

import uvicorn
from websockets import connect

from fake_agent import HELLO, START, frames, line
from qtl.server.app import create_app


def test_dashboard_serves_replay_and_tails_complete_frames(tmp_path):
    sample, result = frames()
    path = tmp_path / "run-a.jsonl"
    path.write_bytes(line(HELLO) + line(START) + line(sample)[:-1])
    (tmp_path / "run-b.jsonl").write_bytes(b'{"type":"hello","type":"error"}\n')
    app = create_app(tmp_path)
    with closing(socket.socket()) as listener:
        listener.bind(("127.0.0.1", 0))
        port = listener.getsockname()[1]
        server = uvicorn.Server(uvicorn.Config(app, log_level="error"))
        worker = threading.Thread(target=server.run, kwargs={"sockets": [listener]}, daemon=True)
        worker.start()
        try:
            deadline = time.monotonic() + 5
            while not server.started:
                assert worker.is_alive() and time.monotonic() < deadline
                time.sleep(.01)

            def get(route):
                with urlopen(f"http://127.0.0.1:{port}{route}", timeout=5) as response:
                    return response.read()

            assert b'Latency timeline' in get("/")
            runs = {r["id"]: r for r in json.loads(get("/api/runs"))}
            assert runs[path.name]["status"] == "running"
            assert "duplicate" in runs["run-b.jsonl"]["message"]

            async def watch():
                async with connect(f"ws://127.0.0.1:{port}/ws") as ws:
                    async def receive():
                        msg = json.loads(await asyncio.wait_for(ws.recv(), timeout=3))
                        assert msg["run_id"] == path.name
                        return msg["frame"]

                    assert await receive() == HELLO
                    assert await receive() == START
                    with path.open("ab") as stream:
                        stream.write(b"\n" + line(result))
                    assert await receive() == sample
                    assert await receive() == result

            asyncio.run(watch())
            runs = {r["id"]: r for r in json.loads(get("/api/runs"))}
            assert runs[path.name]["verdict"]["label"] == "PASS"
        finally:
            server.should_exit = True
            worker.join(5)
            assert not worker.is_alive()
