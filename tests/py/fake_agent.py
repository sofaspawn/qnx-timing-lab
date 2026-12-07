"""Synthetic protocol fixture used exclusively by host tests."""
from contextlib import contextmanager
import json
import socket
from threading import Thread

HELLO = {"type": "hello", "protocol": 1, "os": "linux", "version": "synthetic",
         "arch": "synthetic", "preempt_rt": "unknown", "clock_hz": 1000000000}
START = {"type": "start", "test": "jitter", "priority": 50, "stress": 0,
         "period_us": 1000, "duration_s": 1}


def frames(test="jitter"):
    summary = {"test": test, "count": 2, "min": 16, "max": 18, "p50": 17, "p99": 18,
               "p999": 18, "p9999": 18, "misses": 0, "buckets": [[17, 1], [19, 1]],
               "elapsed_ns": 250000000}
    return [dict(summary, type="window", seq=0),
            dict(summary, type="result", windows=1, reason="completed")]


def line(frame):
    return (json.dumps(frame) + "\n").encode()


@contextmanager
def agent(reply=frames):
    errors = []
    with socket.socket() as server:
        server.bind(("127.0.0.1", 0))
        server.listen()
        server.settimeout(5)

        def respond():
            try:
                conn, _ = server.accept()
                with conn, conn.makefile("rb") as incoming:
                    conn.settimeout(5)
                    conn.sendall(line(HELLO))
                    request = json.loads(incoming.readline())
                    for frame in reply(request["test"]):
                        conn.sendall(line(frame))
            except Exception as exc:
                errors.append(exc)

        thread = Thread(target=respond)
        thread.start()
        try:
            yield "127.0.0.1:" + str(server.getsockname()[1])
        finally:
            thread.join(6)
            assert not thread.is_alive()
            if errors:
                raise errors[0]
