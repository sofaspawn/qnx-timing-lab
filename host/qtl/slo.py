"""Load example or custom policy and evaluate inclusive ceilings."""
from dataclasses import dataclass
from decimal import Decimal
from importlib.resources import files
import json
from pathlib import Path

import yaml

from .analyze import RANKS, TESTS, require, uint, unique_object, validate_start


def load_policy(path=None):
    source = Path(path) if path else files("qtl").joinpath("default.yaml")
    try:
        policy = yaml.safe_load(source.read_text(encoding="utf-8"))
    except yaml.YAMLError as exc:
        raise ValueError(f"invalid SLO YAML: {exc}") from exc
    require(isinstance(policy, dict) and type(policy.get("version")) is int
            and policy["version"] == 1, "expected version 1 SLO")
    tolerance = policy.get("tolerance_pct", 0)
    require(type(tolerance) in (int, float), "invalid tolerance_pct")
    tolerance = Decimal(str(tolerance))
    require(tolerance.is_finite() and tolerance >= 0, "invalid tolerance_pct")
    tests = policy.get("tests")
    require(isinstance(tests, dict) and tests, "missing test policies")
    for test, limits in tests.items():
        require(test in TESTS and isinstance(limits, dict) and limits, "invalid test policy")
        require(all(k in RANKS and uint(v) for k, v in limits.items()), "invalid percentile or ceiling")
    return policy


def load_baseline(path):
    if path is None:
        return None
    baseline = json.loads(Path(path).read_text(encoding="utf-8"), object_pairs_hook=unique_object)
    require(isinstance(baseline, dict) and isinstance(baseline.get("start"), dict)
            and uint(baseline.get("p999")), "baseline requires start and p999")
    validate_start(baseline["start"])
    return baseline


@dataclass(frozen=True)
class Limit:
    metric: str
    observed: int
    ceiling: Decimal | int

    @property
    def passed(self):
        return self.observed <= self.ceiling


def evaluate(start, result, policy, baseline=None):
    limits = policy["tests"].get(start["test"])
    require(limits, f"missing SLO for {start['test']}")
    require(result["count"] > 0, "run has no samples")
    checks = [Limit(k, result[k], v) for k, v in limits.items()]
    if baseline is not None:
        for key in ("test", "period_us", "priority", "stress", "duration_s", "pi"):
            require(baseline["start"].get(key) == start.get(key), f"incompatible baseline {key}")
        tolerance = Decimal(str(policy.get("tolerance_pct", 0)))
        ceiling = baseline["p999"] * (1 + tolerance / 100)
        checks.append(Limit("baseline p999", result["p999"], ceiling))
    return checks
