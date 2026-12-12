"""Package completed recordings and the dashboard for offline use."""
import json
from pathlib import Path

from .analyze import require
from .server.app import RunReader


def export(paths, output, policy=None):
    frames = {}
    catalog = []
    require(output.suffix.lower() in {".htm", ".html"}, "choose an HTML output file")
    if policy:
        require(output.resolve() != policy.resolve(), "output would overwrite policy")
    for path in paths:
        require(output.resolve() != path.resolve(), "output would overwrite input")
        require(path.name not in frames, f"duplicate recording name: {path.name}")
        reader = RunReader()
        frames[path.name] = list(reader.updates(path))
        require(not reader.error, f"{path}: {reader.error}")
        require(reader.offset == path.stat().st_size, f"{path}: partial trailing frame")
        reader.session.completed()
        item = reader.summary(path, policy)
        require(item["verdict"] is not None, item["message"])
        catalog.append(item)
    # Never interpret target-provided text as markup or JS object literals.
    data = json.dumps({"catalog": catalog, "frames": frames}, separators=(",", ":"),
                      allow_nan=False)
    literal = json.dumps(data).replace("<", r"\u003c")
    script = f"<script>window.QTL_SNAPSHOT=JSON.parse({literal})</script>"
    template = Path(__file__).parent / "server/static/index.html"
    html = template.read_text(encoding="utf-8")
    require("window.QTL_SNAPSHOT" in html and "</head>" in html, "missing dashboard template")
    output.write_text(html.replace("</head>", script + "</head>", 1), encoding="utf-8")
