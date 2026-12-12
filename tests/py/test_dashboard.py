import asyncio
from contextlib import closing
import json
from pathlib import Path
import shutil
import subprocess
import socket
import threading
import time
from urllib.request import urlopen

import pytest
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
            assert runs[path.name]["hello"] == HELLO
            assert runs[path.name]["start"] == START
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


@pytest.mark.skipif(not shutil.which("node"), reason="Node required for dashboard JavaScript")
def test_offline_comparison_and_playback():
    html = Path(__file__).parents[2] / "host/qtl/server/static/index.html"
    script = html.read_text().split("<script>")[1].split("</script>")[0]
    # Exercise the shipped script without a network or a browser dependency.
    harness = """
    const assert = require("node:assert/strict");
    const nodes = new Map();
    // A fractional real clock can round the exact 500 ms window boundary down.
    const performance = {now: () => 100};
    function node(id) {
      if (!nodes.has(id)) nodes.set(id, {
        value: "", options: [], style: {},
        replaceChildren(...options) {this.options=options; this.value=options[0].value},
        querySelector(selector) {return node(id + selector)},
        getBoundingClientRect() {return {width:800,height:300}},
        getContext() {return new Proxy({}, {get:()=>()=>{}})}
      });
      return nodes.get(id);
    }
    const document = {getElementById: node};
    function Option(text,value) {Object.assign(this,{text,value})}
    function cancelAnimationFrame() {}
    let step;
    function requestAnimationFrame(callback) {step=callback}
    const catalog = [], frames = {};
    for (const [id,pi,stress,p999] of [["other","on",1,5],["on1","on",0,10],["off1","off",0,50]]) {
      const terminal = {type:"result",elapsed_ns:1e9,p999,count:7};
      catalog.push({id,os:"linux",test:"inversion",status:"completed",start:{pi,stress},terminal});
      frames[id]=[{type:"window",elapsed_ns:5e8,count:4,p99:5,max:6},terminal];
    }
    const window = {QTL_SNAPSHOT:{catalog, frames}, addEventListener(){}};
    """
    checks = """
    assert.equal(node("refresh").hidden,true);
    assert.equal(node("compare").hidden,false);
    assert.equal(node("match").textContent,"Matched settings");
    assert.equal(node("off.track div").style.width,"100%");
    assert.equal(node("on.track div").style.width,"20%");
    assert.equal(node("transport").hidden,false);
    node("speed").value="2";
    node("play").onclick();
    step(lastTick+250);
    assert.equal(node("countA").textContent,"4");
    node("play").onclick();
    assert.equal(node("play").textContent,"Play");
    node("seek").value="1000000000";
    node("seek").oninput();
    assert.equal(node("countA").textContent,"7");
    node("right").value="other";
    node("right").onchange();
    assert.match(node("match").textContent,/differ.*stress/);
    node("right").value="";
    node("right").onchange();
    assert.equal(node("compare").hidden,true);
    """
    subprocess.run(["node"], input=harness + "\n{\n" + script + checks + "\n}", text=True, check=True)
