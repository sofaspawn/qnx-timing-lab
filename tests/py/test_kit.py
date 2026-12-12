from hashlib import sha256
from pathlib import Path
import subprocess
from zipfile import ZipFile

import pytest

from qtl.cli import main


@pytest.mark.parametrize("arch,variant", [("x86_64", "gcc_ntox86_64"), ("aarch64", "gcc_ntoaarch64le")])
def test_extracted_build_plan(tmp_path, arch, variant):
    root = Path(__file__).resolve().parents[2]
    output = tmp_path / "agent.zip"
    args = ["qnx-kit", "--source", str(root), "--arch", arch, "--output", str(output)]
    assert main(args) == 0
    original = output.read_bytes()
    assert main(args) == 0 and output.read_bytes() == original
    with ZipFile(output) as archive:
        assert not any(name.startswith(("evidence/", "out/", "platform/linux/"))
                       for name in archive.namelist())
        archive.extractall(tmp_path)
    for line in (tmp_path / "SHA256SUMS").read_text().splitlines():
        digest, name = line.split()
        assert sha256((tmp_path / name).read_bytes()).hexdigest() == digest
    plan = subprocess.check_output(["make", "-n"], cwd=tmp_path, text=True)
    assert f"qcc -V{variant}" in plan and "platform/qnx/platform_qnx.c" in plan
    assert f"-o out/qnx-{arch}/qtl-agent" in plan
    assert "/proc/boot/qtl-agent=qtl-agent" in (tmp_path / "build/qnx/qnx.build").read_text()
