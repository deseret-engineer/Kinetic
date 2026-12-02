#!/usr/bin/env python3
"""kinetic update: keep Kinetic up to date from a branch of the repository it came from.

    kinetic update [status] [--json]     what is installed, and the last check
    kinetic update check [--json]        fetch the branch and compare (the branch: kinetic settings)
    kinetic update branches [--json]     the repository's branches
    kinetic update apply [--yes]         move to the branch's newest commit, set up, restart the shell

Kinetic is an Omarchy plugin, and its folder (~/.config/omarchy/plugins/
deseret-engineer.kinetic) is a git checkout when it came from `omarchy plugin add`.
Updates happen right there: the branch is fetched into it, the checkout moves to the
branch's newest commit (only forward, or to another branch; never over changes of its
own), Omarchy's validator checks it, and `kinetic setup` follows. `omarchy plugin update`
does the same for the repository's default branch, and setup follows it at the shell's
next start.

A folder that install.sh copied from a working copy is no checkout: updates come from
the repository that working copy came from (install.json), compared in a clone of
Kinetic's own (~/.cache/kinetic/source), and the first update makes the plugin a
checkout of it. The last result is in ~/.local/state/kinetic/update.json (the app
watches it), the last update's output in update.log beside it.
"""
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import settings  # noqa: E402

HOME = os.path.expanduser("~")
KINETIC_HOME = os.environ.get("KINETIC_HOME") or os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PLUGIN_ID = "deseret-engineer.kinetic"
STATE_DIR = os.path.join(os.environ.get("XDG_STATE_HOME") or os.path.join(HOME, ".local/state"), "kinetic")
STATE = os.path.join(STATE_DIR, "update.json")
LOG = os.path.join(STATE_DIR, "update.log")
LOCK = os.path.join(STATE_DIR, "update.lock")
SOURCE = os.path.join(os.environ.get("XDG_CACHE_HOME") or os.path.join(HOME, ".cache"), "kinetic", "source")
# a remote Kinetic may fetch from: https, ssh (git@host:path) or, for tests, a local path or file://
URL = re.compile(r"^(https://[A-Za-z0-9.-]+/[^\s]+|ssh://[^\s]+|[A-Za-z0-9._-]+@[A-Za-z0-9.-]+:[^\s]+|file:///[^\s]+|/[^\s]+)$")
GIT_ENV = dict(os.environ, GIT_TERMINAL_PROMPT="0", GIT_SSH_COMMAND="ssh -o BatchMode=yes", LC_ALL="C")


class Failed(Exception):
    pass


def git(*args, cwd=None, timeout=120):
    try:
        r = subprocess.run(["git", *args], cwd=cwd, capture_output=True, text=True, timeout=timeout, env=GIT_ENV)
    except subprocess.TimeoutExpired:
        raise Failed(f"git {args[0]} took too long (the network?)")
    except OSError:
        raise Failed("needs git (omarchy pkg add git)")
    if r.returncode:
        last = r.stderr.strip().splitlines()[-1] if r.stderr.strip() else f"git {args[0]} failed"
        raise Failed(last.removeprefix("fatal: "))
    return r.stdout.strip()


def linked():
    """Whether the plugin is a link to a working copy (install.sh --link). KINETIC_HOME is already
    resolved by the dispatcher, so the link is looked for where Omarchy keeps the plugin."""
    plugin = os.path.join(os.environ.get("XDG_CONFIG_HOME") or os.path.join(HOME, ".config"), "omarchy", "plugins", PLUGIN_ID)
    return os.path.islink(KINETIC_HOME) or (
        os.path.islink(plugin) and os.path.realpath(plugin) == os.path.realpath(KINETIC_HOME))


def checkout():
    """Whether the plugin's folder is a git checkout of its own (not a link to a working copy)."""
    return os.path.isdir(os.path.join(KINETIC_HOME, ".git")) and not linked()


def repo():
    """Where the history is: the plugin's checkout, or Kinetic's own clone for a copied folder."""
    return KINETIC_HOME if checkout() else SOURCE


def version_in(text):
    m = re.search(r"^KINETIC_VERSION=(\S+)$", text or "", re.M)
    return m.group(1) if m else None


def installed():
    """What runs now: the checkout's commit, or what install.json says for a copied folder."""
    i = settings.installed()
    if checkout():
        branch = git("rev-parse", "--abbrev-ref", "HEAD", cwd=KINETIC_HOME)
        try:
            text = open(os.path.join(KINETIC_HOME, "lib", "kinetic.sh"), encoding="utf-8").read()
        except OSError:
            text = ""
        return {"version": version_in(text), "commit": git("rev-parse", "HEAD", cwd=KINETIC_HOME),
                "branch": None if branch == "HEAD" else branch,
                "source": git("remote", "get-url", "origin", cwd=KINETIC_HOME) if has_origin() else None,
                "dirty": bool(git("status", "--porcelain", "--untracked-files=no", cwd=KINETIC_HOME)),
                "installed": i.get("installed"), "checkout": True}
    return {"version": i.get("version"), "commit": i.get("commit"), "branch": i.get("branch"),
            "source": i.get("source"), "dirty": bool(i.get("dirty")), "installed": i.get("installed"),
            "checkout": False}


def has_origin():
    try:
        return "origin" in git("remote", cwd=KINETIC_HOME).split()
    except Failed:
        return False


def read_state():
    try:
        with open(STATE, encoding="utf-8") as f:
            s = json.load(f)
        return s if isinstance(s, dict) else {}
    except (OSError, ValueError):
        return {}


def write_state(s):
    os.makedirs(STATE_DIR, exist_ok=True)
    fd, tmp = tempfile.mkstemp(dir=STATE_DIR, prefix=".update.")
    with os.fdopen(fd, "w", encoding="utf-8") as f:
        json.dump(s, f, indent=2)
        f.write("\n")
    os.replace(tmp, STATE)  # whole, so the app never reads half of it


def source_url():
    url = installed().get("source")
    if not url:
        raise Failed("this Kinetic did not come from a git repository: update by running install.sh from a newer copy")
    if not URL.match(url):
        raise Failed(f"cannot update from {url}")
    return url


def branch():
    return settings.get("updateBranch")


def fetch(url, b):
    """The branch's newest commit, fetched into repo() (into .git only: the files stay as they are)."""
    if not checkout():
        if os.path.isdir(os.path.join(SOURCE, ".git")):
            try:
                same = git("remote", "get-url", "origin", cwd=SOURCE) == url
            except Failed:
                same = False
            if not same:
                shutil.rmtree(SOURCE)
        if not os.path.isdir(os.path.join(SOURCE, ".git")):
            os.makedirs(os.path.dirname(SOURCE), exist_ok=True)
            shutil.rmtree(SOURCE, ignore_errors=True)
            # history and trees only: nothing is checked out here
            git("clone", "--quiet", "--no-checkout", "--filter=blob:none", "--no-tags", "--", url, SOURCE, timeout=300)
    try:
        git("fetch", "--quiet", "--no-tags", "--prune", "--", url, f"+refs/heads/{b}:refs/remotes/origin/{b}",
            cwd=repo(), timeout=300)
    except Failed as e:
        if "couldn't find remote ref" in str(e):
            raise Failed(f"there is no branch {b}")
        raise
    return git("rev-parse", f"refs/remotes/origin/{b}", cwd=repo())


def show(commit, path):
    try:
        return git("show", f"{commit}:{path}", cwd=repo())
    except Failed:
        return None


def known(commit):
    if not commit or not re.match(r"^[0-9a-f]{7,40}$", commit):
        return False
    try:
        git("cat-file", "-e", f"{commit}^{{commit}}", cwd=repo())
        return True
    except Failed:
        return False


def ancestor(a, b):
    try:
        git("merge-base", "--is-ancestor", a, b, cwd=repo())
        return True
    except Failed:
        return False


def check():
    """-> the state: current, available, ahead, different or unknown (and what changed)."""
    i, b = installed(), branch()
    s = {"checked": int(time.time()), "branch": b, "installed": i}
    latest = fetch(source_url(), b)
    have = i.get("commit")
    s.update(latest=latest, latestVersion=version_in(show(latest, "lib/kinetic.sh")), behind=0, changes=[])
    if have and have == latest:  # the same commit: current, unless it has changes of its own
        s["status"] = "available" if i.get("dirty") and not i.get("checkout") else "current"
    elif known(have) and ancestor(have, latest):
        s["status"] = "available"
        s["behind"] = int(git("rev-list", "--count", f"{have}..{latest}", cwd=repo()))
        s["changes"] = git("log", "--format=%s", "-n", "12", f"{have}..{latest}", cwd=repo()).splitlines()
    elif known(have) and ancestor(latest, have):
        s["status"] = "ahead"  # newer work than the branch has
    else:
        s["status"] = "different" if have else "unknown"  # another branch, or an unknown install
    return s


def checked():
    """check(), recorded for the app, errors included."""
    try:
        s = check()
    except Failed as e:
        s = {"checked": int(time.time()), "branch": branch(), "installed": installed(), "status": "error",
             "error": str(e)}
    write_state(s)
    return s


def branches():
    out = git("ls-remote", "--heads", "--", source_url(), timeout=60)
    names = [line.split("refs/heads/", 1)[1] for line in out.splitlines() if "refs/heads/" in line]
    return sorted((n for n in names if settings.BRANCH.match(n)), key=lambda n: (n not in ("main", "master"), n != "dev", n))


def say(s):
    i = s.get("installed") or {}
    have = f"Kinetic {i.get('version') or '?'}" + (f" ({i.get('branch') or 'detached'} @ {i['commit'][:7]})" if i.get("commit") else "")
    print(f"installed: {have}" + (", with local changes" if i.get("dirty") else ""))
    st = s.get("status")
    if not st:
        print("not checked yet (kinetic update check)")
        return
    if st == "error":
        print(f"could not check: {s.get('error')}")
        return
    latest = f"{s['branch']} @ {s['latest'][:7]}" + (f", Kinetic {s['latestVersion']}" if s.get("latestVersion") else "")
    print({"current": f"up to date with {latest}",
           "available": f"an update: {latest}" + (f", {s['behind']} commits" if s.get("behind") else ""),
           "ahead": f"newer than {latest}: nothing to update",
           "different": f"{latest} is not where this install came from: updating switches to it",
           "unknown": f"{latest}: this install's commit is unknown",
           "updating": f"updating to {latest}…",
           "failed": f"the update to {latest} failed: see {LOG}"}.get(st, st))
    for c in s.get("changes") or []:
        print(f"  · {c}")


def lock():
    """One update at a time: an exclusive lock held for the life of this process."""
    import fcntl
    os.makedirs(STATE_DIR, exist_ok=True)
    fd = os.open(LOCK, os.O_RDWR | os.O_CREAT, 0o600)
    try:
        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        raise Failed("an update is already running")
    return fd


def plugin_era(commit):
    """Whether a commit is a Kinetic that is an Omarchy plugin (0.2 and later)."""
    try:
        m = json.loads(show(commit, "manifest.json") or "null")
    except ValueError:
        return False
    return isinstance(m, dict) and m.get("id") == PLUGIN_ID


def validate(folder):
    """Omarchy's own check of a plugin folder (what `omarchy plugin add` and `update` run)."""
    tool = os.environ.get("KINETIC_UPDATE_VALIDATE") or shutil.which("omarchy-plugin-validate")
    if not tool:
        return None
    r = subprocess.run([*shlex.split(tool), folder], capture_output=True, text=True)
    return None if r.returncode == 0 else (r.stderr.strip() or "it does not validate")


def move_checkout(s):
    """The plugin's checkout to the branch's newest commit: forward, or to another branch.
    Never over changes or commits of its own. Undone if Omarchy's validator refuses it."""
    b, latest = s["branch"], s["latest"]
    here = git("rev-parse", "--abbrev-ref", "HEAD", cwd=KINETIC_HOME)
    old = git("rev-parse", "HEAD", cwd=KINETIC_HOME)
    if git("status", "--porcelain", "--untracked-files=no", cwd=KINETIC_HOME):
        raise Failed(f"the plugin's folder has changes of its own ({KINETIC_HOME}): commit or undo them first")
    if here == b and not ancestor(old, latest):
        raise Failed(f"the plugin's {b} has commits the repository's {b} has not: left as it is")
    # files git does not track (install.sh copies a working copy's new files) that the update
    # brings too: the same ones are set aside for it, different ones are left alone and it stops
    for f in filter(None, git("ls-files", "-z", "--others", "--exclude-standard", cwd=KINETIC_HOME).split("\0")):
        try:
            theirs = git("rev-parse", f"{latest}:{f}", cwd=KINETIC_HOME)
        except Failed:
            continue  # not in the update: no clash
        if git("hash-object", "--", f, cwd=KINETIC_HOME) != theirs:
            raise Failed(f"the plugin's folder has its own {f}, which the update brings too: move it away first")
        os.remove(os.path.join(KINETIC_HOME, f))
    git("checkout", "--quiet", "-B", b, latest, cwd=KINETIC_HOME, timeout=300)
    err = validate(KINETIC_HOME)
    if err:  # back where it was
        if here != "HEAD":
            git("checkout", "--quiet", "-B", here, old, cwd=KINETIC_HOME, timeout=300)
        else:
            git("checkout", "--quiet", "--detach", old, cwd=KINETIC_HOME, timeout=300)
        raise Failed(f"Omarchy's plugin check refused {b} @ {latest[:7]}: {err}")


def into_checkout(s, url):
    """A copied folder, replaced by a checkout of the branch from its repository."""
    if linked():
        raise Failed(f"the plugin is a link to a working copy ({os.path.realpath(KINETIC_HOME)}): update that copy")
    parent = os.path.dirname(KINETIC_HOME.rstrip("/"))
    name = os.path.basename(KINETIC_HOME.rstrip("/"))
    stage = tempfile.mkdtemp(prefix=f".{name}.update.", dir=parent)  # hidden: the shell passes over it
    try:
        git("clone", "--quiet", "--no-tags", "--branch", s["branch"], "--", url, stage, timeout=600)
        git("checkout", "--quiet", "-B", s["branch"], s["latest"], cwd=stage)
        err = validate(stage)
        if err:
            raise Failed(f"Omarchy's plugin check refused {s['branch']} @ {s['latest'][:7]}: {err}")
        old = os.path.join(parent, f".{name}.old.{os.getpid()}")
        os.rename(KINETIC_HOME, old)
        try:
            os.rename(stage, KINETIC_HOME)
        except OSError:
            os.rename(old, KINETIC_HOME)  # the plugin back where it was, never missing
            raise
        shutil.rmtree(old, ignore_errors=True)
    except BaseException:
        shutil.rmtree(stage, ignore_errors=True)
        raise


def apply(yes):
    s = check()
    if s["status"] in ("current", "ahead") and not os.environ.get("KINETIC_UPDATE_FORCE"):
        write_state(s)
        say(s)
        return 0
    if not plugin_era(s["latest"]):
        raise Failed(f"{s['branch']} is a Kinetic from before it was an Omarchy plugin: install it with its own install.sh")
    if not yes:
        say(s)
        if not sys.stdin.isatty():  # nobody to ask: say so where the app can see it
            s.update(status="error", error="nothing installed: an update needs --yes without a terminal")
            write_state(s)
            print("left as it is (no terminal to ask: add --yes)", file=sys.stderr)
            return 1
        if input("Install it? [y/N] ").strip().lower() not in ("y", "yes"):
            print("left as it is")
            return 1
    if linked():
        raise Failed(f"the plugin is a link to a working copy ({os.path.realpath(KINETIC_HOME)}): update that copy with git")
    lock()
    s["status"] = "updating"
    s.pop("error", None)
    write_state(s)
    if checkout():
        move_checkout(s)
    else:
        into_checkout(s, source_url())
    # Setup from the files just checked out (KINETIC_UPDATE_SETUP stands in for it in the
    # tests: words, never shell code). Its output is the update's log.
    setup = shlex.split(os.environ.get("KINETIC_UPDATE_SETUP") or "") or [os.path.join(KINETIC_HOME, "kinetic"), "setup", "--yes"]
    os.makedirs(STATE_DIR, exist_ok=True)
    with open(LOG, "w", encoding="utf-8") as log:
        rc = subprocess.run(setup, cwd=KINETIC_HOME, stdout=log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                            env=dict(os.environ, KINETIC_HOME=KINETIC_HOME)).returncode
    return finished(rc)


def finished(rc):
    """After setup: record it, say so, and restart the shell so the app and the bar load the new version."""
    s = read_state()
    ok = rc == 0
    s["status"] = "current" if ok else "failed"
    s["finished"] = int(time.time())
    if ok:
        s["installed"] = installed()
        s["behind"], s["changes"] = 0, []
    write_state(s)
    title = "Kinetic updated" if ok else "Kinetic could not finish its update"
    body = (f"Now {s.get('latestVersion') or ''} ({s.get('branch')} @ {str(s.get('latest'))[:7]})" if ok
            else f"The new files are in place, but setup stopped; see {LOG}")
    print(f"{title}: {body}")
    if os.environ.get("KINETIC_UPDATE_SETUP"):  # a test: no desktop to tell or restart
        return 0 if ok else 1
    if shutil.which("notify-send"):
        subprocess.run(["notify-send", "-a", "Kinetic", title, body], capture_output=True)
    if ok and shutil.which("omarchy-restart-shell"):
        subprocess.run(["omarchy-restart-shell"], capture_output=True)
    return 0 if ok else 1


def main(argv):
    args = argv[1:]
    as_json = "--json" in args
    # the kinetic dispatcher takes --yes off every command and passes it on as KINETIC_YES=1
    yes = "--yes" in args or "-y" in args or os.environ.get("KINETIC_YES") == "1"
    args = [a for a in args if a not in ("--json", "--yes", "-y")]
    cmd = args[0] if args else "status"
    try:
        if cmd in ("help", "-h", "--help"):
            print(__doc__.split("\n\n", 1)[1].rstrip())
            return 0
        if cmd == "status":
            s = read_state()
            s["installed"] = installed()
            s.setdefault("branch", branch())
            print(json.dumps(s)) if as_json else say(s)
            return 0
        if cmd == "check":
            s = checked()
            print(json.dumps(s)) if as_json else say(s)
            return 1 if s["status"] == "error" else 0
        if cmd == "branches":
            b = branches()
            print(json.dumps(b) if as_json else "\n".join(b))
            return 0
        if cmd == "apply":
            return apply(yes)
        print(f"kinetic update: no command {cmd} (kinetic update help)", file=sys.stderr)
        return 2
    except Exception as e:  # (an update never stays 'updating': the app could not try again)
        msg = str(e) if isinstance(e, Failed) else f"{type(e).__name__}: {e}"
        if cmd == "apply":
            s = read_state()
            s.update(status="error", error=msg, checked=int(time.time()))
            write_state(s)
        print(f"kinetic update: {msg}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
