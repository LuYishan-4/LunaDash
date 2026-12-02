#!/usr/bin/env python3
"""Print a greetd config.toml whose login screen is tuigreet, listing LunaDash with the other
Wayland sessions. The terminal, the greeter's account and any [general] settings are kept.

Exit status 3: the config starts a greeter of its own choice, which is kept (nothing printed).
Exit status 4: --autologin was asked for, but the config already logs someone in.
"""
import argparse
import pwd
import sys
import tomllib
from pathlib import Path

GREETER = "tuigreet --time --remember --remember-session --sessions /usr/share/wayland-sessions"
SESSION = "/usr/bin/lunadash-session"

parser = argparse.ArgumentParser()
parser.add_argument("config", type=Path)
parser.add_argument("--autologin", metavar="USER")
parser.add_argument("--dry-run", action="store_true", help="do not require the greeter account")
args = parser.parse_args()

config = tomllib.loads(args.config.read_text()) if args.config.exists() else {}
greeter = config.get("default_session", {})
command = greeter.get("command", "").split()
# Distributions ship agreety, greetd's own prompt, as the default.
if command and Path(command[0]).name not in ("agreety", "tuigreet"):
    sys.exit(3)
if args.autologin and "initial_session" in config:
    sys.exit(4)
user = greeter.get("user", "greeter")
if not args.dry_run:
    try:
        pwd.getpwnam(user)
    except KeyError:
        sys.exit(f"The greeter account {user!r} does not exist; set it in {args.config}.")

config["default_session"] = {"command": GREETER, "user": user}
if args.autologin:
    config["initial_session"] = {"command": SESSION, "user": args.autologin}
config.setdefault("terminal", {"vt": 1})


def value(item):
    if isinstance(item, bool):
        return "true" if item else "false"
    if isinstance(item, int):
        return str(item)
    return '"' + str(item).replace("\\", "\\\\").replace('"', '\\"') + '"'


print("\n\n".join(f"[{name}]\n" + "\n".join(f"{key} = {value(item)}" for key, item in table.items())
                  for name, table in config.items()))
