import json
import re

import pytest

from fake_agent import HELLO, START, frames, line
from qtl.cli import main


def test_export_offline(tmp_path):
    run, out = tmp_path / 'demo.jsonl', tmp_path / 'lab.html'
    hello = dict(HELLO, version="</script><script>alert('oops')</script>")
    records = [hello, START, *frames()]
    run.write_bytes(b''.join(map(line, records)))
    assert main(['export', str(run), '--output', str(out)]) == 0
    html = out.read_text()
    assert hello["version"] not in html
    encoded = re.search(r'window.QTL_SNAPSHOT=JSON.parse\((.*?)\)</script>', html)[1]
    data = json.loads(json.loads(encoded))
    assert data['frames'][run.name] == records
    assert data['catalog'][0]['verdict']['passed']


@pytest.mark.parametrize('extra', [b'{', b'{}\n'])
def test_export_rejects_corruption(tmp_path, extra):
    run, out = tmp_path / 'demo.jsonl', tmp_path / 'lab.html'
    run.write_bytes(b''.join(map(line, [HELLO, START, *frames()])) + extra)
    assert main(['export', str(run), '--output', str(out)]) == 2
    assert not out.exists()
