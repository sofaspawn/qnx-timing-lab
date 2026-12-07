"""Collect one TCP session, saving both directions for later replay."""
import select
import signal
import socket
import threading
import time
from urllib.parse import urlsplit

from .analyze import MAX_FRAME, Session, decode, require, validate_start
from .store import append, encode


def endpoint(target):
    parsed = urlsplit(f"//{target}")
    require(parsed.hostname and not (parsed.path or parsed.query or parsed.fragment
                                    or parsed.username or parsed.password), "invalid target")
    port = parsed.port if parsed.port is not None else 7878
    require(port > 0, "invalid target port")
    return parsed.hostname, port


def collect(target, start, stream, announce):
    validate_start(start)
    session = Session()
    with socket.create_connection(endpoint(target), timeout=10) as conn:
        pending = bytearray()
        interrupted = False

        def interrupt(_signum, _frame):
            nonlocal interrupted
            interrupted = True

        in_main = threading.current_thread() is threading.main_thread()
        previous = signal.signal(signal.SIGINT, interrupt) if in_main else None
        try:
            deadline = time.monotonic() + 10
            while not session.terminal:
                if interrupted:
                    if not session.start:
                        raise ValueError("interrupted before start")
                    if not session.stopped:
                        stop = {"type": "stop"}
                        conn.sendall(encode(stop))
                        append(stream, encode(stop))
                        session.accept(stop)
                        deadline = time.monotonic() + 10
                require(time.monotonic() < deadline, "agent timed out")
                if b"\n" not in pending:
                    if not select.select([conn], [], [], 0.25)[0]:
                        continue
                    chunk = conn.recv(8192)
                    require(chunk, "agent disconnected before terminal frame")
                    pending.extend(chunk)
                end = pending.find(b"\n")
                if end < 0:
                    require(len(pending) < MAX_FRAME, "oversized frame")
                    continue
                data = bytes(pending[:end + 1])
                del pending[:end + 1]
                frame = decode(data)
                require(frame.get("type") in ("hello", "error", "window", "result"),
                        "agent sent host-only or unknown frame")
                session.accept(frame)
                append(stream, data)
                announce(frame)
                if frame["type"] == "hello":
                    conn.sendall(encode(start))
                    append(stream, encode(start))
                    session.accept(start)
                    deadline = time.monotonic() + start["duration_s"] + 15
        finally:
            if in_main:
                signal.signal(signal.SIGINT, previous)
    session.completed()
    return session
