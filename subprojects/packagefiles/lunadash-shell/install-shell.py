#!/usr/bin/env python3
"""Installs the LunaDash shell's runtime files: Slint sources, translations, images,
theme.json and LICENSE, without the repository's scripts, tests or CI.

Usage (a Meson install script): install-shell.py SOURCE_DIR INSTALL_DIR
"""
import os
import shutil
import sys
from pathlib import Path

SUFFIXES = {".slint", ".po", ".svg", ".png", ".jpg", ".jpeg", ".webp", ".gif"}
NAMES = {"theme.json", "LICENSE"}
SKIPPED_DIRECTORIES = {".git", ".github", "bin", "extras", "packaging", "scripts", "tests"}


def main() -> int:
    source, install_dir = Path(sys.argv[1]), Path(sys.argv[2])
    # INSTALL_DIR is absolute; a staged install puts it under DESTDIR.
    destination = Path(os.environ.get("DESTDIR", "") + str(install_dir))
    dry_run = bool(os.environ.get("MESON_INSTALL_DRY_RUN"))
    quiet = bool(os.environ.get("MESON_INSTALL_QUIET"))
    count = 0
    for directory, subdirectories, files in os.walk(source):
        subdirectories[:] = sorted(d for d in subdirectories if d not in SKIPPED_DIRECTORIES)
        relative = Path(directory).relative_to(source)
        for name in sorted(files):
            if Path(name).suffix.lower() not in SUFFIXES and name not in NAMES:
                continue
            target = destination / relative / name
            count += 1
            if dry_run:
                continue
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(Path(directory) / name, target)
    if not quiet:
        print(f"Installing {count} LunaDash shell files to {destination}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
