"""Prepare a reproducible, source-only QNX agent handoff from a QTL checkout."""
from hashlib import sha256
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

from .analyze import require

# Avoid globbing a developer's tree, which can contain vendor material.
SOURCES = (
    "LICENSE", "agent/main.c", "platform/qnx/platform_qnx.c",
    "core/platform.h", "core/hist.c", "core/hist.h", "core/proto.c", "core/proto.h",
    "core/runner.c", "core/runner.h", "core/stress.c", "core/test_jitter.c",
    "core/test_ipc.c", "core/test_inversion.c", "build/qnx/targets.mk",
    "build/qnx/qnx.build", "docs/PROTOCOL.md", "docs/QNX_NOTES.md",
    "scripts/qnx_build.sh", "scripts/qnx_ci.sh", "scripts/qnx_validate.sh",
    "scripts/validate_target.py",
)


def package(root, arch, output):
    require(output.suffix.lower() == ".zip", "choose a .zip output")
    files = {}
    root = root.resolve()
    for name in SOURCES:
        path = root / name
        require(path.resolve() == path, f"refusing symbolic link in kit: {name}")
        files[name] = path.read_bytes()
    files["Makefile"] = f".DEFAULT_GOAL := qnx-{arch}\ninclude build/qnx/targets.mk\n".encode()
    files["README.txt"] = f"""QNX Timing Lab | QNX OS 8.0 | {arch}

Verify the extracted source archive with sha256sum -c SHA256SUMS.
Use make -n for a preview. With the licensed SDP 8.0 environment active,
run make and export QTL_AGENT_DIR="$PWD/out/qnx-{arch}".
Include build/qnx/qnx.build in the target IFS as described in docs/QNX_NOTES.md.
The installed agent path is /proc/boot/qtl-agent. Run it after network startup.
Use the separately installed qtl Python host for collection and replay.
The unattended QEMU workflow in scripts/qnx_ci.sh is x86_64 only.
No SDK, image, compiled binary or target measurements are included.
""".encode()
    files["SHA256SUMS"] = "".join(f"{sha256(data).hexdigest()}  {name}\n"
                                for name, data in sorted(files.items())).encode()
    with ZipFile(output, "w") as archive:
        for name, data in sorted(files.items()):
            entry = ZipInfo(name)
            entry.external_attr = (0o100755 if name.endswith(".sh") else 0o100644) << 16
            archive.writestr(entry, data, compress_type=ZIP_DEFLATED)
    print(f"QNX 8.0 · {arch} · source kit · {output}")
    print(f"make qnx-{arch} → out/qnx-{arch}/qtl-agent")
    print("IFS · build/qnx/qnx.build → /proc/boot/qtl-agent")
    print("SHA256SUMS included · no cross-build performed")
