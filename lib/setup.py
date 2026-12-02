#!/usr/bin/env python3
"""Setup's state: whether what Kinetic runs outside its plugin folder matches the folder.

Kinetic is an Omarchy plugin: the shell loads its panel and app straight from the
plugin's folder, and `kinetic` runs from there too. What cannot run from there is
set up by `kinetic setup` (lib/setup.sh): the wallpaper engine and the Hyprland
plugin, built from source, the engine's user service, the pill bar, the menu rows
and hooks. Setup records what it set up from in install.json; when the folder
changes (`omarchy plugin update`, `kinetic update`, install.sh), the fingerprint
no longer matches and setup runs again.

    setup.py status [--json]     ready | needed | outdated | running | failed
    setup.py fingerprint         what the plugin folder's setup is made from, as one hash
    setup.py begin               setup started (setup.json, which the app watches)
    setup.py step <text>         the step it is on
    setup.py done                setup finished: records install.json
    setup.py fail <error>        setup stopped

needed: never set up from a plugin (nothing, or Kinetic 0.1's install), and asks
first. outdated: set up before, from other files; follows by itself. failed: the
last setup from these files stopped, and is not retried without being asked.
"""
import fcntl
import hashlib
import json
import os
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
KINETIC_HOME = os.environ.get("KINETIC_HOME") or os.path.dirname(HERE)
HOME = os.path.expanduser("~")
DATA = os.path.join(os.environ.get("XDG_DATA_HOME") or os.path.join(HOME, ".local/share"), "kinetic")
STATE_DIR = os.path.join(os.environ.get("XDG_STATE_HOME") or os.path.join(HOME, ".local/state"), "kinetic")
INSTALLED = os.path.join(DATA, "install.json")
STATE = os.path.join(STATE_DIR, "setup.json")
LOG = os.path.join(STATE_DIR, "setup.log")
LOCK = os.path.join(STATE_DIR, "setup.lock")

# What setup does not use: the shell loads the QML live, and the rest is for people.
SKIP_DIRS = {".git", "__pycache__", "docs", "tests", "shell"}
SKIP_PATHS = {os.path.join("modules", "wall", "build")}  # a working copy's own engine build
SKIP_FILES = {"preview.png", "LICENSE"}


def version():
    with open(os.path.join(KINETIC_HOME, "lib", "kinetic.sh"), encoding="utf-8") as f:
        for line in f:
            if line.startswith("KINETIC_VERSION="):
                return line.split("=", 1)[1].strip()
    return None


def fingerprint(home=KINETIC_HOME):
    """One hash of every file setup builds or installs from, and of where the plugin is."""
    h = hashlib.sha256(f"home={os.path.realpath(home)}\0".encode())
    for d, dirs, names in os.walk(home):
        dirs[:] = sorted(x for x in dirs if x not in SKIP_DIRS and not x.startswith(".")
                         and os.path.relpath(os.path.join(d, x), home) not in SKIP_PATHS)
        for n in sorted(names):
            if n in SKIP_FILES or n.endswith((".md", ".pyc")) or n.startswith("."):
                continue
            p = os.path.join(d, n)
            if os.path.islink(p) or not os.path.isfile(p):
                continue
            h.update(os.path.relpath(p, home).encode() + b"\0")
            with open(p, "rb") as f:
                h.update(hashlib.sha256(f.read()).digest())
            h.update(b"\1" if os.access(p, os.X_OK) else b"\0")
    return h.hexdigest()


def read(path):
    try:
        with open(path, encoding="utf-8") as f:
            v = json.load(f)
        return v if isinstance(v, dict) else {}
    except (OSError, ValueError):
        return {}


def write(path, value):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    fd, tmp = tempfile.mkstemp(dir=os.path.dirname(path), prefix="." + os.path.basename(path) + ".")
    with os.fdopen(fd, "w", encoding="utf-8") as f:
        json.dump(value, f, indent=2)
        f.write("\n")
    os.replace(tmp, path)  # whole, so the app never reads half of it


def running():
    """Whether a setup holds the lock right now."""
    try:
        fd = os.open(LOCK, os.O_RDONLY)
    except OSError:
        return False
    try:
        fcntl.flock(fd, fcntl.LOCK_SH | fcntl.LOCK_NB)
        return False
    except BlockingIOError:
        return True
    finally:
        os.close(fd)


def git(*args):
    try:
        r = subprocess.run(["git", "-C", KINETIC_HOME, *args], capture_output=True, text=True, timeout=20,
                           env=dict(os.environ, GIT_TERMINAL_PROMPT="0", LC_ALL="C"))
    except (OSError, subprocess.SubprocessError):
        return ""
    return r.stdout.strip() if r.returncode == 0 else ""


def source():
    """Where the plugin's files came from, for `kinetic update`: the folder's own git checkout
    (an `omarchy plugin add`), else what install.sh said about the working copy it copied
    (KINETIC_SOURCE, JSON), else what was recorded before."""
    if os.path.isdir(os.path.join(KINETIC_HOME, ".git")):
        branch = git("rev-parse", "--abbrev-ref", "HEAD")
        return {"source": git("remote", "get-url", "origin") or None,
                "branch": branch if branch and branch != "HEAD" else None,
                "commit": git("rev-parse", "HEAD") or None,
                "dirty": bool(git("status", "--porcelain", "--untracked-files=no")),
                "checkout": True}
    given = os.environ.get("KINETIC_SOURCE")
    if given:
        try:
            s = json.loads(given)
        except ValueError:
            s = None
        if isinstance(s, dict):
            return {k: s.get(k) for k in ("source", "branch", "commit", "dirty")} | {"checkout": False}
    old = read(INSTALLED)
    return {k: old.get(k) for k in ("source", "branch", "commit", "dirty")} | {"checkout": False}


def status():
    inst, st = read(INSTALLED), read(STATE)
    installed = bool(inst.get("fingerprint"))
    fp = fingerprint()
    s = {"version": version(), "installedVersion": inst.get("version"), "installed": installed,
         "home": KINETIC_HOME, "log": LOG, "step": st.get("step"), "error": None}
    if running():
        s["state"] = "running"
    elif installed and inst.get("fingerprint") == fp:
        s["state"] = "ready"
    elif st.get("status") == "failed" and st.get("fingerprint") == fp:
        s["state"], s["error"] = "failed", st.get("error") or "setup stopped"
    elif installed:
        s["state"] = "outdated"
    else:
        s["state"] = "needed"
        s["previous"] = inst.get("version")  # Kinetic 0.1's install.sh, which setup moves over
    return s


def say(s):
    v = s.get("version")
    print({"ready": f"Kinetic {v} is set up",
           "needed": f"Kinetic {v} is not set up yet: kinetic setup"
                     + (f" (it moves Kinetic {s['previous']} over)" if s.get("previous") else ""),
           "outdated": f"Kinetic {v} changed since it was set up ({s.get('installedVersion')}): kinetic setup",
           "running": "setting up" + (f": {s['step']}" if s.get("step") else "…"),
           "failed": f"the last setup stopped: {s.get('error')}. Its log: {LOG}"}.get(s["state"], s["state"]))


def main(argv):
    args = argv[1:]
    cmd = args[0] if args else "status"
    if cmd == "status":
        s = status()
        print(json.dumps(s)) if "--json" in args else say(s)
        return 0
    if cmd == "fingerprint":
        print(fingerprint())
        return 0
    if cmd == "begin":
        write(STATE, {"status": "running", "step": "starting", "fingerprint": fingerprint(), "started": int(time.time())})
        return 0
    if cmd == "step" and len(args) == 2:
        s = read(STATE)
        s.update(status="running", step=args[1])
        write(STATE, s)
        return 0
    if cmd == "fail" and len(args) == 2:
        s = read(STATE)
        s.update(status="failed", error=args[1], finished=int(time.time()))
        write(STATE, s)
        return 0
    if cmd == "done":
        fp = fingerprint()
        # home: the plugin's place in Omarchy's plugins folder (a link, for a linked working copy),
        # which the cleanup checks for
        home = os.environ.get("KINETIC_PLUGIN_DIR") or KINETIC_HOME
        inst = {"version": version(), "home": home, "fingerprint": fp, "setup": int(time.time())}
        inst.update(source())
        inst["installed"] = read(INSTALLED).get("installed") or inst["setup"]
        write(INSTALLED, inst)
        write(STATE, {"status": "done", "step": None, "fingerprint": fp, "finished": inst["setup"]})
        return 0
    print(f"setup.py: no command {cmd}", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
