"""Write flushed NDJSON and replay complete sessions."""
from datetime import datetime, timezone
import json
from pathlib import Path
from uuid import uuid4

from .analyze import MAX_FRAME, Session, decode, require


def new_log(directory):
    directory = Path(directory)
    directory.mkdir(parents=True, exist_ok=True)
    name = f"run-{datetime.now(timezone.utc):%Y%m%dT%H%M%SZ}-{uuid4().hex}.jsonl"
    return (directory / name).open("xb")


def encode(frame):
    data = (json.dumps(frame, separators=(",", ":"), ensure_ascii=False, allow_nan=False) + "\n").encode()
    require(len(data) <= MAX_FRAME, "oversized frame")
    return data


def append(stream, data):
    stream.write(data)
    stream.flush()


def replay(path):
    session = Session()
    with Path(path).open("rb") as stream:
        for number, line in enumerate(iter(lambda: stream.readline(MAX_FRAME + 1), b""), 1):
            try:
                session.accept(decode(line))
            except ValueError as exc:
                raise ValueError(f"{path}:{number}: {exc}") from exc
    session.completed()
    return session
