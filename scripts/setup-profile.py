#!/usr/bin/env python3
"""Save the installer's choices: the desktop shell and the finished first-install guide."""

import argparse
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
from pathlib import Path


def get_ludash_version():
    """Read the project version from meson.build."""
    meson_file = Path(__file__).resolve().parents[1] / "meson.build"
    try:
        content = meson_file.read_text()
        match = re.search(r"^\s*version:\s*'([^']+)'", content, re.M)
        if match:
            return match.group(1)
    except Exception:
        pass
    return "unknown"


def plain_path(path):
    """Reject symlink parents, including dangling links, before writing."""
    for parent in reversed((path, *path.parents)):
        if parent.is_symlink():
            raise ValueError(f"Setup path is a symbolic link: {parent}")
        if parent != path and parent.exists() and not parent.is_dir():
            raise ValueError(f"Setup parent is not a directory: {parent}")


def xdg_path(name, fallback):
    path = Path(os.environ.get(name) or fallback).expanduser()
    if not path.is_absolute():
        raise ValueError(f"{name} must be an absolute path")
    return path


def create_missing(path, content):
    # An existing file, directory or link is never replaced.
    if path.exists() or path.is_symlink():
        print(f"Preserved: {path}")
        return
    plain_path(path)
    path.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
    try:
        descriptor = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    except FileExistsError:
        print(f"Preserved: {path}")
        return
    with os.fdopen(descriptor, "wb") as output:
        output.write(content)
    print(f"Created: {path}")


SHELLS = ("lunadash", "custom", "none")


def write_session(shell, command=""):
    """Record the desktop shell choice in config.toml's [session].

    LunaDash writes it: it keeps the rest of the file as it is, and first takes over the
    settings of older versions.
    """
    if shell not in SHELLS:
        raise ValueError(f"The shell must be one of: {', '.join(SHELLS)}")
    arguments = shlex.split(command) if command else []
    if shell == "custom" and not arguments:
        raise ValueError("A custom shell needs a command, for example --shell-command waybar")
    changes = {"shell": shell}
    if arguments:
        changes["shellCommand"] = arguments
    compositor = shutil.which("lunadash-compositor")
    if not compositor:
        raise ValueError("lunadash-compositor is not installed, so the shell choice was not saved")
    result = subprocess.run([compositor, "--set-session", json.dumps(changes)],
                            capture_output=True, text=True, check=False)
    if result.returncode:
        raise ValueError(result.stderr.strip() or "Could not save the shell choice")
    print(f"Desktop shell: {shell}{' (' + ' '.join(arguments) + ')' if arguments else ''}")


def mark_complete(state, apps):
    """Record the finished first-install guide so it does not open again."""
    marker = state / "lunadash/setup/complete.json"
    content = json.dumps({"version": get_ludash_version(), "apps": apps}, indent=2).encode() + b"\n"
    create_missing(marker, content)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--complete", action="store_true")
    parser.add_argument("--apps", default="none")
    parser.add_argument("--shell", choices=SHELLS,
                        help="desktop shell for LunaDash sessions (written to config.toml)")
    parser.add_argument("--shell-command", default="",
                        help="the custom shell's command line, for example 'waybar -c ~/bar'")
    args = parser.parse_args()
    if args.shell_command and args.shell != "custom":
        parser.error("--shell-command needs --shell custom")
    if os.geteuid() == 0:
        parser.error("Run setup as your normal user.")
    state = xdg_path("XDG_STATE_HOME", str(Path.home() / ".local/state"))
    if args.shell:
        write_session(args.shell, args.shell_command)
    if args.complete:
        mark_complete(state, args.apps)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as error:
        print(f"Setup failed: {error}", file=sys.stderr)
        sys.exit(1)
