#!/usr/bin/env python3
"""Builds the slintlu binary with cargo and copies it to OUTPUT.

Usage: build-slintlu.py CARGO MANIFEST TARGET_DIR OUTPUT
"""
import shutil
import subprocess
import sys
from pathlib import Path


def main() -> int:
    cargo, manifest, target_dir, output = sys.argv[1:]
    result = subprocess.call([
        cargo, "build", "--release", "--locked", "--bin", "slintlu",
        "--manifest-path", manifest, "--target-dir", target_dir,
    ])
    if result != 0:
        return result
    shutil.copy2(Path(target_dir) / "release" / "slintlu", output)
    return 0


if __name__ == "__main__":
    sys.exit(main())
