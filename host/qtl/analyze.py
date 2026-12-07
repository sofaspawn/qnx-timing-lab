"""Validate v1 frames and aggregate a single ordered measurement session."""
from collections import Counter
from dataclasses import dataclass, field
import json

MAX_FRAME = 65536
TESTS = ("jitter", "ipc", "inversion")
RANKS = {"p50": 5000, "p99": 9900, "p999": 9990, "p9999": 9999}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def uint(value):
    return type(value) is int and value >= 0


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        require(key not in result, f"duplicate field {key}")
        result[key] = value
    return result


def invalid_constant(value):
    raise ValueError(f"invalid JSON constant {value}")


def decode(line):
    require(len(line) <= MAX_FRAME and line.endswith(b'\n'), "oversized or incomplete frame")
    frame = json.loads(line.decode("utf-8"), object_pairs_hook=unique_object,
                       parse_constant=invalid_constant)
    require(isinstance(frame, dict), "expected a JSON object")
    return frame


def validate_start(frame):
    require(frame.get("type") == "start" and frame.get("test") in TESTS, "invalid start")
    for key, low, high in (("period_us", 1, 1000000), ("priority", 3, 99),
                           ("stress", 0, 3), ("duration_s", 1, 3600)):
        n = frame.get(key)
        require(uint(n) and low <= n <= high, f"{key} must be in {low}..{high}")
    if frame["test"] == "inversion":
        require(frame.get("pi") in ("on", "off"), "inversion requires PI mode")
    else:
        require("pi" not in frame, "PI mode applies only to inversion")


def upper_bound(value):
    width = 1 << max(0, value.bit_length() - 4)
    return value // width * width + width - 1


def histogram(frame):
    count = frame.get("count")
    require(uint(count) and uint(frame.get("misses")), "invalid count or misses")
    require(frame["test"] == "jitter" or frame["misses"] == 0, "unexpected misses")
    rows = frame.get("buckets")
    require(isinstance(rows, list), "missing histogram")
    buckets = {}
    last = -1
    total = 0
    for pair in rows:
        require(isinstance(pair, list) and len(pair) == 2, "invalid bucket")
        upper, n = pair
        require(uint(upper) and upper > last and upper_bound(upper) == upper
                and uint(n) and n > 0, "invalid bucket bound or count")
        buckets[upper] = n
        last = upper
        total += n
    require(total == count, "bucket counts disagree with count")
    if count == 0:
        require(all(k in frame and frame[k] is None for k in ("min", "max", *RANKS)),
                "empty summary needs null extrema and percentiles")
        return buckets
    lo, hi = frame.get("min"), frame.get("max")
    require(uint(lo) and uint(hi) and lo <= hi and upper_bound(lo) == next(iter(buckets))
            and upper_bound(hi) == last, "extrema disagree with histogram")
    for name, fraction in RANKS.items():
        rank = (count * fraction + 9999) // 10000
        seen = 0
        for upper, n in buckets.items():
            seen += n
            if seen >= rank:
                require(uint(frame.get(name)) and frame[name] == min(upper, hi),
                        f"{name} disagrees with histogram")
                break
    return buckets


@dataclass
class Session:
    hello: dict = field(default_factory=dict)
    start: dict = field(default_factory=dict)
    terminal: dict = field(default_factory=dict)
    stopped: bool = False
    windows: int = 0
    elapsed: int = 0
    misses: int = 0
    buckets: Counter = field(default_factory=Counter)
    minimum: int | None = None
    maximum: int | None = None

    def accept(self, frame):
        kind = frame.get("type")
        require(not self.terminal, "frame follows terminal message")
        if kind == "error":
            require(frame.get("code") in ("protocol", "config", "platform", "internal")
                    and isinstance(frame.get("message"), str), "invalid error frame")
            self.terminal = frame
        elif not self.hello:
            require(kind == "hello" and type(frame.get("protocol")) is int
                    and frame["protocol"] == 1, "expected protocol v1 hello")
            require(frame.get("os") in ("qnx", "linux")
                    and frame.get("preempt_rt") in ("yes", "no", "unknown", "na")
                    and all(isinstance(frame.get(k), str) for k in ("version", "arch"))
                    and uint(frame.get("clock_hz")) and frame["clock_hz"] > 0, "invalid hello")
            self.hello = frame
        elif not self.start:
            validate_start(frame)
            self.start = frame
        elif kind == "stop":
            require(not self.stopped, "duplicate stop")
            self.stopped = True
        else:
            require(kind in ("window", "result") and frame.get("test") == self.start["test"],
                    "unexpected frame or test")
            elapsed = frame.get("elapsed_ns")
            require(uint(elapsed) and elapsed >= self.elapsed, "invalid elapsed time")
            self.elapsed = elapsed
            buckets = histogram(frame)
            if kind == "window":
                require(uint(frame.get("seq")) and frame["seq"] == self.windows, "window sequence gap")
                self.windows += 1
                self.buckets.update(buckets)
                self.misses += frame["misses"]
                if frame["count"]:
                    self.minimum = frame["min"] if self.minimum is None else min(self.minimum, frame["min"])
                    self.maximum = frame["max"] if self.maximum is None else max(self.maximum, frame["max"])
            else:
                require(frame.get("reason") in ("completed", "stopped"), "invalid result reason")
                require(uint(frame.get("windows")) and frame["windows"] == self.windows
                        and buckets == self.buckets and frame["misses"] == self.misses
                        and frame["min"] == self.minimum and frame["max"] == self.maximum,
                        "result disagrees with emitted windows")
                self.terminal = frame

    def completed(self):
        if self.terminal.get("type") == "error":
            raise ValueError(f"{self.terminal['code']}: {self.terminal['message']}")
        require(bool(self.terminal), "incomplete run (missing result)")
        require(not self.stopped and self.terminal["reason"] == "completed", "run was interrupted")
        require(self.terminal["count"] > 0, "run has no samples")
        return self.terminal
