# SPDX-License-Identifier: MIT
"""Check that the compiler accepts paths outside the Windows ANSI code page."""

from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


compiler, fixture = map(Path, sys.argv[1:])
with tempfile.TemporaryDirectory(prefix="grandleon-content-paths-") as directory:
    root = Path(directory)
    source = root / "project.json"
    output = root / "reference.gpk"
    shutil.copyfile(fixture, source)
    subprocess.run([compiler, source, output], check=True)

    unicode_dir = root / "revisão 日本語"
    unicode_dir.mkdir()
    unicode_source = unicode_dir / "projeto 地図.json"
    unicode_output = unicode_dir / "campaña 世界.gpk"
    shutil.copyfile(source, unicode_source)
    subprocess.run([compiler, unicode_source, unicode_output], check=True)
    assert unicode_output.read_bytes() == output.read_bytes()
