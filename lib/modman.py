#!/usr/bin/env python3
"""Kinetic's module manager: manifests, dependencies, and adding modules.

A module is a folder with a module.sh (its commands) and a module.json (its
manifest: what it is, what it needs, and its pages in the app). Kinetic's own
modules live in $KINETIC_HOME/modules; the ones you add live in
$KINETIC_MODULES_USER (~/.local/share/kinetic-modules), so reinstalling Kinetic
keeps them, and they can never stand in for one of Kinetic's own.

    modman.py list [--json]                    every module, its state, what it needs
    modman.py inspect [--json] <source>        fetch and check a module and the dependencies
                                               it would bring, into a staging folder; runs nothing
    modman.py install <source> [--yes] [--no-enable]
                                               inspect, ask, install it all, switch it on
    modman.py install --staged <dir> [--yes]   install exactly what an inspect staged
    modman.py remove <id> [--yes] [--force]    remove a module you added
    modman.py update <id> [--yes]              fetch it again from where it came from
    modman.py plan-enable <id>                 the modules to switch on first (it needs them)
    modman.py plan-disable <id>                the modules that stop with it (they need it)
    modman.py validate <dir>                   check a module folder's manifest

A source is a GitHub link (https://github.com/owner/repo, optionally
/tree/<ref>/<subfolder>), any https git link ending in .git, a folder, or a
.zip / .tar.gz / .tar.xz archive. Fetching runs nothing from the module:
installing does, so nothing is installed without a yes.
"""
import bz2
import gzip
import json
import lzma
import os
import re
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
import time
import zipfile

HOME = os.path.expanduser("~")
KINETIC_HOME = os.environ.get("KINETIC_HOME") or os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILTIN = os.path.join(KINETIC_HOME, "modules")
USER = os.environ.get("KINETIC_MODULES_USER") or os.path.join(
    os.environ.get("XDG_DATA_HOME") or os.path.join(HOME, ".local/share"), "kinetic-modules")
CACHE = os.path.join(os.environ.get("XDG_CACHE_HOME") or os.path.join(HOME, ".cache"), "kinetic")
STAGING = os.path.join(CACHE, "staging")
# the app's own files, in the Kinetic plugin: a module's pages import "../kinetic-ui/components"
APP_UI = os.path.join(KINETIC_HOME, "shell", "kinetic")
RECORD = ".kinetic-install.json"

ID = re.compile(r"^[a-z][a-z0-9-]{0,31}$")
# the dispatcher's own commands, which it matches before any module, and the app's own pages
RESERVED = {"help", "version", "modules", "module", "app", "panel", "status", "reload", "update", "settings"}
RESERVED_PAGES = {"modules", "settings"}
# Semantic Versioning (semver.org): MAJOR.MINOR.PATCH, an optional -pre.release and +build.
# MINOR and PATCH may be left out (1.2 is 1.2.0), as in a requirement such as >=1.2.
VERSION = re.compile(r"^(0|[1-9]\d*)(\.(0|[1-9]\d*)){0,2}"  # MAJOR, then MINOR and PATCH
                     r"(-[0-9A-Za-z-]+(\.[0-9A-Za-z-]+)*)?"  # -pre.release
                     r"(\+[0-9A-Za-z-]+(\.[0-9A-Za-z-]+)*)?$")  # +build
MAX_DEPTH = 8  # how deep dependencies may nest
REFUSAL = "kinetic module: "  # begins the line a refusal is printed as


class Refused(Exception):
    """Something Kinetic won't do, with the reason to show the user."""


def read_json(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def write_json(path, data):
    with open(path, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=2)


def needs(m, mid):
    """Whether module manifest `m` can't work without module `mid` (an optional requirement doesn't count)."""
    return any(r["id"] == mid and not r["optional"] for r in m["requires"])


def kinetic_version():
    try:
        for line in open(os.path.join(KINETIC_HOME, "lib/kinetic.sh"), encoding="utf-8"):
            if line.startswith("KINETIC_VERSION="):
                return line.split("=", 1)[1].strip()
    except OSError:
        pass
    return "0"


def vkey(v):
    """A sort key in Semantic Versioning's order: by MAJOR, MINOR, PATCH; a
    pre-release (1.0.0-beta.2) ranks below its release, its identifiers compared
    one by one (numbers numerically and below words); build metadata (+...) is
    ignored. Something unreadable ranks as 0.0.0."""
    m = re.match(r"^\s*v?(\d+)(?:\.(\d+))?(?:\.(\d+))?(?:-([0-9A-Za-z.-]+))?(?:\+[0-9A-Za-z.-]+)?\s*$", str(v))
    if not m:
        return ((0, 0, 0), (1,))
    core = tuple(int(x or 0) for x in m.group(1, 2, 3))
    if not m.group(4):
        return (core, (1,))
    return (core, (0,) + tuple((0, int(p), "") if p.isdigit() else (1, 0, p) for p in m.group(4).split(".")))


def satisfies(have, want):
    """'>=1.2' style: >=, >, ==, <=, <; a bare version means >=."""
    if not want:
        return True
    m = re.match(r"^\s*(>=|<=|==|>|<)?\s*(\S+)\s*$", str(want))
    if not m:
        return False
    op, v = m.group(1) or ">=", vkey(m.group(2))
    h = vkey(have)
    return {">=": h >= v, ">": h > v, "==": h == v, "<=": h <= v, "<": h < v}[op]


# ---------- manifests ----------

def summary_line(path):
    try:
        for line in open(path, encoding="utf-8", errors="replace"):
            if line.startswith("# kinetic:summary="):
                return line.split("=", 1)[1].strip()
    except OSError:
        pass
    return ""


def load_manifest(d, builtin=False):
    """A module folder's manifest, checked. Raises Refused with every problem."""
    sh = os.path.join(d, "module.sh")
    path = os.path.join(d, "module.json")
    if os.path.isfile(path):
        try:
            m = read_json(path)
        except (OSError, ValueError) as e:
            raise Refused(f"module.json does not read: {e}")
        if not isinstance(m, dict):
            raise Refused("module.json is not an object")
    else:  # an older module: only its summary line
        m = {"id": os.path.basename(d.rstrip("/")), "summary": summary_line(sh)}
    problems = []
    mid = m.get("id")
    if not isinstance(mid, str) or not ID.match(mid):
        problems.append("id: lowercase letters, digits and dashes, starting with a letter")
    elif mid in RESERVED and not builtin:
        problems.append(f"id: {mid} is one of kinetic's own commands")
    m.setdefault("name", (mid or "?").capitalize())
    m.setdefault("summary", summary_line(sh))
    m.setdefault("version", kinetic_version() if builtin else "0.0.0")
    m.setdefault("icon", "󰏗")
    m.setdefault("order", 500)
    m.setdefault("requires", [])
    m.setdefault("pages", [])
    m.setdefault("engineGroups", [])
    m.setdefault("hooks", [])
    for k in ("name", "summary", "icon", "author"):
        if k in m and not isinstance(m[k], str):
            problems.append(f"{k}: text")
    if not isinstance(m["version"], str) or not VERSION.match(m["version"]):
        problems.append("version: like 1.2.0")
    if not isinstance(m["order"], (int, float)):
        problems.append("order: a number")
    if m.get("kinetic") and not satisfies(kinetic_version(), m["kinetic"]):
        problems.append(f"needs Kinetic {m['kinetic']} (this is {kinetic_version()})")
    reqs = []
    for r in m["requires"] if isinstance(m["requires"], list) else [None]:
        if isinstance(r, str):
            r = {"id": r}
        if not isinstance(r, dict) or not isinstance(r.get("id"), str) or not ID.match(r["id"]):
            problems.append("requires: entries are an id, or {id, why, source, version, optional}")
            continue
        if r.get("source") is not None and not isinstance(r["source"], str):
            problems.append(f"requires {r['id']}: source is a link")
        reqs.append({"id": r["id"], "why": str(r.get("why", "")), "source": r.get("source"),
                     "version": r.get("version"), "optional": bool(r.get("optional", False))})
    m["requires"] = reqs
    pages = []
    for p in m["pages"] if isinstance(m["pages"], list) else [None]:
        well_formed = (isinstance(p, dict) and isinstance(p.get("id"), str) and ID.match(p["id"])
                       and isinstance(p.get("qml"), str))
        if not well_formed:
            problems.append("pages: entries are {id, label, about, icon, qml, order}")
            continue
        if p["id"] in RESERVED_PAGES:
            problems.append(f"pages: {p['id']} is one of the app's own pages")
            continue
        q = p["qml"]
        if q.startswith("builtin:"):
            if not builtin:
                problems.append(f"page {p['id']}: builtin: pages are Kinetic's own")
        elif q.startswith("/") or ".." in q.split("/") or not q.endswith(".qml"):
            problems.append(f"page {p['id']}: qml is a .qml file inside the module")
        elif not os.path.isfile(os.path.join(d, q)):
            problems.append(f"page {p['id']}: {q} is missing")
        pages.append({"id": p["id"], "label": str(p.get("label", m["name"])), "about": str(p.get("about", "")),
                      "icon": str(p.get("icon", m["icon"])), "qml": q, "order": p.get("order", m["order"]),
                      "hero": bool(p.get("hero", False)), "search": bool(p.get("search", False)),
                      "props": p.get("props") if isinstance(p.get("props"), dict) else {}})
    m["pages"] = pages
    if not isinstance(m["hooks"], list) or any(h not in ("install", "uninstall") for h in m["hooks"]):
        problems.append("hooks: any of install, uninstall")
    if not os.path.isfile(sh):
        problems.append("module.sh is missing")
    if problems:
        raise Refused(f"{mid or d}: " + "; ".join(problems))
    return m


def module_dirs():
    """id -> (folder, builtin) for every installed module; Kinetic's own win."""
    found = {}
    for base, builtin in ((BUILTIN, True), (USER, False)):
        if not os.path.isdir(base):
            continue
        for name in sorted(os.listdir(base)):
            d = os.path.join(base, name)
            if os.path.isfile(os.path.join(d, "module.sh")) and name not in found and ID.match(name):
                found[name] = (d, builtin)
    return found


def installed():
    """id -> manifest (with dir, builtin, record) of every module that loads."""
    out = {}
    for mid, (d, builtin) in module_dirs().items():
        try:
            m = load_manifest(d, builtin)
        except Refused as e:  # listed anyway, so it can be seen and removed
            m = {"id": mid, "name": mid, "summary": f"(broken: {e})", "version": "0", "icon": "󰀦", "order": 999,
                 "requires": [], "pages": [], "engineGroups": [], "hooks": [], "broken": str(e)}
        m["dir"], m["builtin"] = d, builtin
        try:
            m["record"] = read_json(os.path.join(d, RECORD))
        except (OSError, ValueError):
            m["record"] = None
        out[mid] = m
    return out


def ask_active(mods, ids):
    """Each module's own answer to `active`, sharing one facts snapshot."""
    env = dict(os.environ, KINETIC_HOME=KINETIC_HOME)
    fd, facts = tempfile.mkstemp(prefix="kinetic-facts.")
    os.close(fd)
    env["KINETIC_FACTS"] = facts
    out = {mid: None for mid in ids}
    try:
        # Fill the snapshot once, then ask every module at the same time: they only read it.
        subprocess.run(["bash", "-c", 'source "$KINETIC_HOME/lib/kinetic.sh" && facts >/dev/null'],
                       env=env, capture_output=True, timeout=10)
        running = {}
        for mid in ids:
            d = mods[mid]["dir"]
            try:
                running[mid] = subprocess.Popen([os.path.join(d, "module.sh"), "active"],
                                                stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True,
                                                env=dict(env, KINETIC_MODULE=mid, KINETIC_MODULE_DIR=d))
            except OSError:
                pass
        deadline = time.monotonic() + 8  # for all of them together
        for mid, p in running.items():
            try:
                said = p.communicate(timeout=max(0.1, deadline - time.monotonic()))[0].strip()
            except subprocess.TimeoutExpired:
                p.kill()
                p.communicate()
                continue
            answer = said.splitlines()[-1] if said else ""
            out[mid] = {"true": True, "false": False}.get(answer)  # anything else: unknown (None)
    except subprocess.TimeoutExpired:
        pass
    finally:
        os.unlink(facts)
    return out


def listing(with_active=True):
    """Every module, in the app's order, as `kinetic modules --json` gives it (the app's sidebar and Modules page)."""
    mods = installed()
    ids = sorted(mods, key=lambda i: (mods[i]["order"], i))
    active = ask_active(mods, ids) if with_active else {}
    rows = []
    for mid in ids:
        m = mods[mid]
        record = m["record"] or {}
        reqs = []
        for r in m["requires"]:
            have = mods.get(r["id"])
            reqs.append(dict(r, installed=have is not None, active=active.get(r["id"]),
                             versionOk=bool(have) and satisfies(have["version"], r.get("version"))))
        pages = []
        for p in m["pages"]:
            p = dict(p)
            if not p["qml"].startswith("builtin:"):
                p["qml"] = os.path.join(m["dir"], p["qml"])
            pages.append(p)
        rows.append({
            "id": mid, "name": m["name"], "summary": m["summary"], "version": m["version"], "icon": m["icon"],
            "author": m.get("author", "Kinetic" if m["builtin"] else ""), "order": m["order"],
            "builtin": m["builtin"], "source": record.get("source"), "commit": record.get("commit"),
            "requires": reqs, "requiredBy": [o for o in ids if needs(mods[o], mid)],
            "pages": pages, "engineGroups": m["engineGroups"], "active": active.get(mid), "broken": m.get("broken"),
        })
    return rows


# ---------- dependency order for switching ----------

def plan_enable(target):
    """The modules `target` needs that are off, in the order to switch them on (what they need first)."""
    mods = installed()
    if target not in mods:
        raise Refused(f"no module named '{target}'")
    order, seen = [], set()

    def visit(mid, chain):
        if mid in chain:
            raise Refused("modules need each other in a circle: " + " -> ".join(chain + [mid]))
        if mid in seen:
            return
        seen.add(mid)
        for r in mods[mid]["requires"]:
            if r["optional"]:
                continue
            if r["id"] not in mods:
                how = f": kinetic module install {r['source']}" if r.get("source") else ""
                raise Refused(f"{mid} needs {r['id']}, which is not installed{how}")
            visit(r["id"], chain + [mid])
            order.append(r["id"])

    visit(target, [])
    deduped = list(dict.fromkeys(order))
    active = ask_active(mods, deduped)
    return [m for m in deduped if active.get(m) is False]


def plan_disable(target):
    """The modules that are on and need `target`, even through others: they stop with it."""
    mods = installed()
    out, seen = [], set()

    def visit(mid):
        for o, m in mods.items():
            if o not in seen and needs(m, mid):
                seen.add(o)
                visit(o)
                out.append(o)

    visit(target)
    active = ask_active(mods, out)
    return [m for m in out if active.get(m)]


# ---------- sources ----------

GITHUB = re.compile(r"^https://(github\.com|gitlab\.com|codeberg\.org)/([A-Za-z0-9_.-]+)/([A-Za-z0-9_.-]+?)(\.git)?"
                    r"(/(tree|-/tree|src/branch)/([A-Za-z0-9_./-]+?))?/?$")
ARCHIVE_SUFFIX = re.compile(r"\.(zip|tar|tar\.gz|tgz|tar\.xz|txz|tar\.bz2)$", re.I)


def parse_source(src):
    """-> (kind, location, ref, subfolder): kind git, dir, zip or tar."""
    src = src.strip()
    if src.startswith("-") or "\n" in src:
        raise Refused("that is not a link or a path")
    if src.startswith("file://"):
        if os.environ.get("KINETIC_ALLOW_FILE_URLS") != "1":
            src = src[7:]  # a dropped file: a path
        else:
            return "git", src, None, ""
    m = GITHUB.match(src)
    if m:
        host, owner, repo, _, _, _, rest = m.groups()
        ref, sub = None, ""
        if rest:  # tree/<ref>/<sub...>: the ref is the first part
            parts = rest.split("/")
            ref, sub = parts[0], "/".join(parts[1:])
        return "git", f"https://{host}/{owner}/{repo}.git", ref, sub
    if re.match(r"^https://[A-Za-z0-9.-]+/[A-Za-z0-9_./~-]+\.git$", src):
        return "git", src, None, ""
    if re.match(r"^[a-z]+://", src):
        raise Refused("only GitHub, GitLab and Codeberg links, https git links ending in .git, folders and archives")
    path = os.path.abspath(os.path.expanduser(src))
    if os.path.isdir(path):
        return "dir", path, None, ""
    suffix = ARCHIVE_SUFFIX.search(path)
    if os.path.isfile(path) and suffix:
        return ("zip" if suffix.group(1).lower() == "zip" else "tar"), path, None, ""
    raise Refused(f"no folder or archive at {path}")


def fetch(src, into, find=None):
    """Fetches a source into `into`, running nothing from it -> (root, record).
    find(base, sub) picks the root in what was fetched (a module's, by default)."""
    kind, loc, ref, sub = parse_source(src)
    os.makedirs(into)
    base = os.path.join(into, "src")
    record = {"source": src, "fetched": int(time.time())}
    if kind == "git":
        try:
            record.update(clone(loc, ref, base))
        except subprocess.TimeoutExpired:
            raise Refused(f"could not fetch {loc}: it took too long")
    elif kind == "dir":
        check_tree(loc)  # before copying: a folder too big is refused uncopied
        shutil.copytree(loc, base, symlinks=True, ignore=shutil.ignore_patterns(".git"))
    else:
        unpack_archive(kind, loc, base)
    check_tree(base)
    root = (find or find_root)(base, sub)
    shutil.rmtree(os.path.join(root, ".git"), ignore_errors=True)
    return root, record


def clone(url, ref, dest):
    """A shallow clone with no hooks, no submodules and no password prompt, held to the limits -> {commit, ref}.
    What arrives is kept as one pack file no bigger than MAX_ARCHIVE (the file size limit git runs under), and
    the commit's tree is counted against the limits before any of it is checked out. Git itself runs under
    the kernel's limits (`limited`): an object in a pack names its own size, and git takes that much memory."""
    if not shutil.which("git"):
        raise Refused("needs git (omarchy pkg add git)")
    # No hooks, one thread unpacking, files over the limit never held in memory whole, and no filter
    # downloading more on checkout (Git LFS, if the user has it set up).
    git = limited(["git", "-c", "core.hooksPath=/dev/null", "-c", "pack.threads=1",
                   "-c", f"core.bigFileThreshold={MAX_BYTES}"], GIT_MEMORY)
    env = dict(os.environ, GIT_TERMINAL_PROMPT="0", GIT_LFS_SKIP_SMUDGE="1")
    cmd = git + ["-c", "fetch.unpackLimit=1",  # always one pack file, never loose objects: one file to bound
                 "clone", "--quiet", "--depth", "1", "--no-recurse-submodules", "--no-checkout"]
    if ref:
        cmd += ["--branch", ref]
    r = subprocess.run(cmd + ["--", url, dest], capture_output=True, text=True, timeout=180, env=env)
    if r.returncode:
        # git says little when its pack writer dies at a limit (the file's size, or memory)
        if "index-pack" in r.stderr or "ut of memory" in r.stderr:
            raise Refused(f"could not fetch {url}: it is too big (over about {round(MAX_ARCHIVE >> 20, -1)} MB to download) or broken")
        why = r.stderr.strip().splitlines()[-1] if r.stderr.strip() else "git failed"
        raise Refused(f"could not fetch {url}: {why}")
    head = subprocess.run(git + ["-C", dest, "rev-parse", "--verify", "--quiet", "HEAD"], capture_output=True, text=True)
    if head.returncode:
        raise Refused(f"nothing to fetch at {url}: the repository is empty")
    check_git_tree(git, dest, env)
    r = subprocess.run(git + ["-C", dest, "checkout", "--quiet", "--force", "HEAD"], capture_output=True, text=True,
                       timeout=180, env=env)
    if r.returncode:
        why = r.stderr.strip().splitlines()[-1] if r.stderr.strip() else "git failed"
        raise Refused(f"could not unpack {url}: {why}")
    return {"commit": head.stdout.strip(), "ref": ref}


def limited(cmd, memory):
    """The command, run under the kernel's limits (prlimit, from util-linux): no file it writes grows past
    MAX_ARCHIVE, its address space stays within `memory` and its processor time within MAX_SECONDS. What reads
    fetched data runs this way, so a parser or decoder led astray fails there, whatever it was led to."""
    if not shutil.which("prlimit"):
        raise Refused("needs prlimit (omarchy pkg add util-linux)")
    return ["prlimit", f"--fsize={MAX_ARCHIVE}", f"--as={memory}", f"--cpu={MAX_SECONDS}", "--"] + cmd


def check_git_tree(git, repo, env):
    """Counts a fetched commit's files and folders against the limits, and refuses links, before the checkout."""
    limits = Limits()
    with subprocess.Popen(git + ["-C", repo, "ls-tree", "-r", "-t", "-l", "HEAD"], stdout=subprocess.PIPE,
                          stderr=subprocess.DEVNULL, env=env) as p:
        try:
            for line in p.stdout:  # <mode> <type> <id> <size or ->\t<path>, a line an entry (odd paths are quoted)
                fields = line.split(b"\t", 1)[0].split()
                if len(fields) != 4:
                    raise Refused("could not read what was fetched")
                mode, kind, _, size = fields
                if mode == b"120000":
                    raise Refused("it may not contain links")
                is_file = kind == b"blob"
                limits.count(int(size) if is_file else 0, is_file=is_file)
        except BaseException:
            p.kill()  # at the first entry over the limits: the rest is never listed
            raise
    if p.returncode:
        raise Refused("could not read what was fetched")


def find_root(d, sub):
    """The module's folder in what was fetched: the link's subfolder, the top, or an archive's one folder."""
    root = os.path.normpath(os.path.join(d, sub)) if sub else d
    if os.path.commonpath([root, d]) != d:  # not startswith: /x/src2 starts with /x/src
        raise Refused("that subfolder leaves the repository")
    if os.path.isfile(os.path.join(root, "module.sh")):
        return root
    inner = [os.path.join(root, n) for n in os.listdir(root) if not n.startswith(".")] if os.path.isdir(root) else []
    if len(inner) == 1 and os.path.isfile(os.path.join(inner[0], "module.sh")):
        return inner[0]  # an archive with one folder in it
    raise Refused("no module.sh there: a module is a folder with module.sh and module.json")


# ---------- limits: nothing is copied or unpacked before they are checked ----------
#
# An archive can expand a thousandfold, and its index alone can be made huge, so archives are held to the
# limits while their index is read, entry by entry, and unpacked only once the whole index is within them.

MAX_FILES = 4000
MAX_ENTRIES = 5000  # files and folders together
MAX_BYTES = 64 * 1024 * 1024  # the files' contents
# The archive file itself, and what a tar may unpack to on the way: the contents, plus 3 KiB an entry
# (its header, the padding to 512 bytes, a long name's extra header), plus a little.
MAX_ARCHIVE = MAX_BYTES + MAX_ENTRIES * 3072 + (1 << 20)
# The memory an xz decoder may ask for. An xz file names its own dictionary size, up to 4 GiB, and the decoder
# takes that much before any output: this allows every xz preset (-9 needs 65 MiB) and refuses the rest.
MAX_DECODER = 72 * 1024 * 1024
# The kernel's limits on the processes that read what was fetched (`limited`): the address space of the one
# unpacking an archive (Python, the decoder and what tarfile or zipfile keep of the index) and of git, and
# the processor time of either.
MAX_MEMORY = 256 * 1024 * 1024
GIT_MEMORY = 1024 * 1024 * 1024
MAX_SECONDS = 120
TOO_HARD = "could not read that archive: it needs too much memory or time to unpack"
TOO_BIG = f"too big (over {MAX_FILES} files, {MAX_ENTRIES} files and folders, or 64 MB)"

ZIP_DIRECTORY_ENTRY = b"PK\x01\x02"  # begins each entry of a zip's central directory (its index)
GZIP_MAGIC, BZIP2_MAGIC, XZ_MAGIC = b"\x1f\x8b", b"BZh", b"\xfd7zXZ\x00"
# How a zip's entries may be packed. Stored and deflate need next to no memory (a 32 KiB window) and bzip2 a few
# MiB at most; LZMA names its own dictionary size, which zipfile gives no way to limit, so it is refused, as is
# anything newer.
ZIP_METHODS = (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED, zipfile.ZIP_BZIP2)
ARCHIVE_ERRORS = (OSError, EOFError, ValueError, NotImplementedError, RuntimeError,
                  zipfile.BadZipFile, tarfile.TarError, lzma.LZMAError)


class Limits:
    """Counts entries against the limits and refuses at the first one over them."""

    def __init__(self):
        self.files = self.entries = self.size = 0

    def count(self, size=0, is_file=False):
        self.entries += 1
        self.files += is_file
        self.size += max(size, 0)
        if self.files > MAX_FILES or self.entries > MAX_ENTRIES or self.size > MAX_BYTES:
            raise Refused(TOO_BIG)


def check_tree(root):
    """A folder within the limits (.git aside), with no links in it: nothing may point outside."""
    limits = Limits()
    for dirpath, dirnames, filenames in os.walk(root):
        if ".git" in dirnames:
            dirnames.remove(".git")
        for name in dirnames + filenames:
            path = os.path.join(dirpath, name)
            if os.path.islink(path):
                raise Refused(f"it may not contain links ({os.path.relpath(path, root)})")
        for _ in dirnames:
            limits.count()
        for name in filenames:
            limits.count(os.path.getsize(os.path.join(dirpath, name)), is_file=True)


def unpack_archive(kind, path, dest):
    """Checks a zip or tar archive against the limits, then unpacks it into dest: in a process of its own
    (`modman.py unpack`, unpack_here) under the kernel's limits, so that whatever an archive leads tarfile,
    zipfile or a decoder to, it ends there, within MAX_MEMORY and MAX_SECONDS."""
    cmd = limited([sys.executable, "-B", os.path.abspath(__file__), "unpack", kind, path, dest], MAX_MEMORY)
    try:
        r = subprocess.run(cmd, capture_output=True, text=True, timeout=2 * MAX_SECONDS)
    except subprocess.TimeoutExpired:
        raise Refused(TOO_HARD)
    said = r.stderr.strip().splitlines()[-1:]
    if r.returncode == 1 and said and said[0].startswith(REFUSAL):
        raise Refused(said[0][len(REFUSAL):])
    if r.returncode:
        raise Refused(TOO_HARD)  # killed at a limit, or out of memory where nothing could say so


def unpack_here(kind, path, dest):
    """unpack_archive's work, in this process."""
    try:
        if os.path.getsize(path) > MAX_ARCHIVE:
            raise Refused(TOO_BIG)
        if kind == "zip":
            unpack_zip(path, dest)
        else:
            unpack_tar(path, dest)
    except MemoryError:
        raise Refused(TOO_HARD)
    except ARCHIVE_ERRORS as e:
        raise Refused(f"could not read that archive: {e}")


def unpack_zip(path, dest):
    # zipfile reads a zip's whole index as it opens it, however many entries that holds. Each entry it can
    # read begins with the entry signature, so there are at most as many as the file holds signatures.
    if count_occurrences(path, ZIP_DIRECTORY_ENTRY) > MAX_ENTRIES:
        raise Refused(TOO_BIG)
    limits = Limits()
    with zipfile.ZipFile(path) as z:
        for info in z.infolist():
            name = info.filename
            is_link = stat.S_ISLNK(info.external_attr >> 16)  # the Unix mode, kept in the high bits
            if name.startswith("/") or ".." in name.split("/") or is_link:
                raise Refused(f"the archive has an unsafe entry: {name}")
            if info.flag_bits & 1:
                raise Refused(f"the archive is encrypted: {name}")
            if info.compress_type not in ZIP_METHODS:
                raise Refused(f"the archive is packed in a way Kinetic does not unpack (repack it as a plain zip): {name}")
            limits.count(info.file_size, is_file=not info.is_dir())
        z.extractall(dest)  # zipfile writes no more of an entry than its file_size


def unpack_tar(path, dest):
    # Read twice as a stream: first the entries alone, counted, then unpacked (counted again as they are:
    # the file could have changed in between).
    def counted(tar):
        limits = Limits()
        for entry in tar:
            limits.count(entry.size if entry.isfile() else 0, is_file=entry.isfile())
            yield entry

    with open(path, "rb") as f, open_tar_stream(f) as tar:
        for _ in counted(tar):
            pass
    with open(path, "rb") as f, open_tar_stream(f) as tar:
        # the data filter refuses paths outside, absolute paths and links leading out
        tar.extractall(dest, members=counted(tar), filter="data")


def open_tar_stream(f):
    """A tar archive (plain, gzip, bzip2 or xz) as a stream of entries, never unpacked past MAX_ARCHIVE bytes:
    tarfile reads a long name or pax header whole, whatever size it claims. The decoders' own memory is
    bounded too: gzip's and bzip2's by their formats (32 KiB and a few MiB), xz's by MAX_DECODER."""
    magic = f.read(len(XZ_MAGIC))
    f.seek(0)
    if magic.startswith(GZIP_MAGIC):
        f = gzip.GzipFile(fileobj=f)
    elif magic.startswith(BZIP2_MAGIC):
        f = bz2.BZ2File(f)
    elif magic.startswith(XZ_MAGIC):
        f = XZReader(f)
    return tarfile.open(fileobj=BoundedReader(f, MAX_ARCHIVE), mode="r|")


class XZReader:
    """Reads what an .xz file unpacks to, its decoder held to MAX_DECODER of memory (lzma.LZMAFile has no
    such limit). Streams one after another, with zero padding between them, read as one, as xz does."""

    def __init__(self, f):
        self.f, self.decoder, self.ended = f, self.new_decoder(), False

    @staticmethod
    def new_decoder():
        return lzma.LZMADecompressor(lzma.FORMAT_XZ, memlimit=MAX_DECODER)

    def read(self, n=-1):
        if n is None or n < 0:
            n = MAX_ARCHIVE + 1  # all of it: BoundedReader refuses anything longer anyway
        while not self.ended:
            if self.decoder.eof:  # a stream ended: another may follow, after padding
                data = self.decoder.unused_data.lstrip(b"\0")
                while not data:
                    chunk = self.f.read(1 << 16)
                    if not chunk:
                        self.ended = True
                        return b""
                    data = chunk.lstrip(b"\0")
                self.decoder = self.new_decoder()
            elif self.decoder.needs_input:
                data = self.f.read(1 << 16)
                if not data:
                    raise EOFError("the xz data ends early")
            else:
                data = b""
            try:
                out = self.decoder.decompress(data, n)
            except lzma.LZMAError as e:
                if "emory" in str(e):  # "Memory usage limit exceeded": liblzma's LZMA_MEMLIMIT_ERROR
                    raise Refused(f"its xz compression needs more than {MAX_DECODER >> 20} MB of memory to unpack")
                raise
            if out:
                return out
        return b""


class BoundedReader:
    """Reads a stream, refusing once more than `limit` bytes have come out of it."""

    def __init__(self, f, limit):
        self.f, self.left = f, limit

    def read(self, n=-1):
        want = self.left + 1 if n is None or n < 0 else min(n, self.left + 1)  # one over shows it is over
        data = self.f.read(want)
        self.left -= len(data)
        if self.left < 0:
            raise Refused(TOO_BIG)
        return data


def count_occurrences(path, pattern):
    """How many times `pattern` (which can't overlap itself) is in a file, read a megabyte at a time."""
    n, carry = 0, b""
    with open(path, "rb") as f:
        while chunk := f.read(1 << 20):
            data = carry + chunk
            n += data.count(pattern)
            carry = data[-(len(pattern) - 1):]  # too short to hold a whole one: none is counted twice
    return n


def contents(root, m):
    """What a module brings, for the question before installing: files, app pages, hooks, commands."""
    with open(os.path.join(root, "module.sh"), encoding="utf-8", errors="replace") as f:
        sh = f.read()
    commands = set(re.findall(r"^\s+([a-z][a-z-]*)\)", sh, re.M)) - {"help"}  # its case labels
    return {"files": sum(len(f) for _, _, f in os.walk(root)), "pages": [p["label"] for p in m["pages"]],
            "hooks": m["hooks"], "commands": sorted(commands)[:20]}


# ---------- inspect: everything a yes would install ----------

def inspect(src):
    """Fetches a module and every dependency it would bring into a staging folder, checks them all, and
    writes there the plan that a yes carries out (plan.json). Runs nothing from them."""
    os.makedirs(STAGING, exist_ok=True)
    stage = tempfile.mkdtemp(prefix="stage-", dir=STAGING)
    have = installed()
    plan, optional = [], []  # plan: dependencies before what needs them

    def planned(mid):
        return next((p["manifest"] for p in plan if p["id"] == mid), None)

    def visit(source, reason, depth, chain):
        if depth > MAX_DEPTH:
            raise Refused("dependencies nest too deep")
        root, record = fetch(source, os.path.join(stage, f"{len(plan)}-{depth}"))
        m = load_manifest(root)
        mid = m["id"]
        if mid in chain:
            raise Refused("modules need each other in a circle: " + " -> ".join(chain + [mid]))
        if mid in have and have[mid]["builtin"]:
            raise Refused(f"'{mid}' is one of Kinetic's own modules: a module you add needs another id")
        if planned(mid):
            return
        for r in m["requires"]:
            there = have.get(r["id"]) or planned(r["id"])
            if there:
                if not satisfies(there["version"], r.get("version")):
                    raise Refused(f"{mid} needs {r['id']} {r['version']}, and {there['version']} is here")
            elif r["optional"]:
                optional.append({"id": r["id"], "for": mid, "why": r["why"], "source": r.get("source")})
            elif not r.get("source"):
                raise Refused(f"{mid} needs {r['id']}, which is not installed and has no link to fetch it from")
            else:
                why = f"needed by {m['name']}" + (f": {r['why']}" if r["why"] else "")
                visit(r["source"], why, depth + 1, chain + [mid])
        plan.append(plan_entry(m, root, record, reason, have.get(mid)))

    try:
        visit(src, "requested", 0, [])
    except Refused:
        shutil.rmtree(stage, ignore_errors=True)
        raise
    except (OSError, ValueError, tarfile.TarError, zipfile.BadZipFile, subprocess.TimeoutExpired) as e:
        shutil.rmtree(stage, ignore_errors=True)
        raise Refused(f"could not read that module: {e}")
    result = {"staging": stage, "modules": [{k: v for k, v in p.items() if k != "manifest"} for p in plan],
              "optional": optional,
              "warning": "Installing runs these modules' code on your computer, with your permissions. "
                         "Only install modules from people you trust."}
    write_json(os.path.join(stage, "plan.json"), result)
    return result


def plan_entry(m, root, record, reason, current):
    """One module in an install plan; `current` is the installed module it replaces, if any."""
    return {"id": m["id"], "name": m["name"], "version": m["version"], "summary": m["summary"],
            "author": m.get("author", ""), "icon": m["icon"], "source": record["source"],
            "commit": record.get("commit"), "reason": reason, "replaces": current["version"] if current else None,
            "contains": contents(root, m), "path": root, "record": record, "manifest": m}


def describe_plan(plan):
    """An install plan as the lines shown before asking."""
    lines = []
    for p in plan["modules"]:
        what = ("update " + p["replaces"] + " -> " if p["replaces"] else "") + p["version"]
        lines.append(f"  {p['name']} ({p['id']} {what}) {p['reason']}")
        lines.append(f"      from {p['source']}" + (f" @ {p['commit'][:10]}" if p.get("commit") else ""))
        c = p["contains"]
        bits = [f"{c['files']} files"]
        if c["pages"]:
            bits.append(f"app pages: {', '.join(c['pages'])}")
        if c["hooks"]:
            bits.append(f"runs on {'/'.join(c['hooks'])}")
        lines.append("      " + ", ".join(bits))
    for o in plan["optional"]:
        lines.append(f"  optional, not installed: {o['id']} (for {o['for']}{': ' + o['why'] if o['why'] else ''})")
    return "\n".join(lines)


def confirm(question, yes):
    """A yes: given (--yes), else asked on the terminal; no terminal is a no."""
    if yes:
        return True
    if not (sys.stdin.isatty() and sys.stderr.isatty()):
        print(f"{question} (no terminal to ask: add --yes)", file=sys.stderr)
        return False
    sys.stderr.write(question + " [y/N] ")
    sys.stderr.flush()
    return sys.stdin.readline().strip().lower() in ("y", "yes")


def run_hook(d, mid, hook):
    """Runs a module's install or uninstall step -> whether it succeeded."""
    env = dict(os.environ, KINETIC_HOME=KINETIC_HOME, KINETIC_MODULE=mid, KINETIC_MODULE_DIR=d)
    r = subprocess.run([os.path.join(d, "module.sh"), hook], env=env, timeout=600)
    return r.returncode == 0


def install_staged(stage, yes, quiet=False):
    """Installs what `inspect` staged, after a yes, dependencies first -> the ids installed. A module whose
    install step fails is taken out again (the version it replaced put back)."""
    try:
        plan = read_json(os.path.join(stage, "plan.json"))
    except (OSError, ValueError):
        raise Refused("nothing staged there (inspect it first)")
    if os.path.realpath(stage).rsplit("/", 1)[0] != os.path.realpath(STAGING):
        raise Refused("not a Kinetic staging folder")
    if not quiet:
        print("Kinetic would install:\n" + describe_plan(plan) + "\n\n" + plan["warning"], file=sys.stderr)
    if not confirm("Install?", yes):
        shutil.rmtree(stage, ignore_errors=True)
        raise Refused("not installed")
    os.makedirs(USER, exist_ok=True)
    done = []
    for p in plan["modules"]:  # dependencies first
        dest = os.path.join(USER, p["id"])
        old = dest + ".old"
        shutil.rmtree(old, ignore_errors=True)
        if os.path.exists(dest):
            os.rename(dest, old)
        shutil.copytree(p["path"], dest)
        sh = os.path.join(dest, "module.sh")
        os.chmod(sh, os.stat(sh).st_mode | 0o755)
        rec = dict(p["record"], installed=int(time.time()), version=p["version"],
                   requiredBy=None if p["reason"] == "requested" else p["reason"])
        write_json(os.path.join(dest, RECORD), rec)
        # the app's own files, for the module's pages: import "../kinetic-ui/components"
        if p["contains"]["pages"]:
            try:
                os.symlink(APP_UI, os.path.join(dest, "kinetic-ui"))
            except OSError:
                pass
        if "install" in p["contains"]["hooks"] and not run_hook(dest, p["id"], "install"):
            shutil.rmtree(dest, ignore_errors=True)
            if os.path.exists(old):
                os.rename(old, dest)
            raise Refused(f"{p['id']}: its install step failed; nothing of it was kept"
                          + (f" (installed before it: {', '.join(done)})" if done else ""))
        shutil.rmtree(old, ignore_errors=True)
        done.append(p["id"])
    shutil.rmtree(stage, ignore_errors=True)
    return done


def remove(mid, yes, force):
    """Removes a module you added -> the dependencies it brought that nothing needs any more."""
    mods = installed()
    if mid not in mods:
        raise Refused(f"no module named '{mid}'")
    m = mods[mid]
    if m["builtin"]:
        raise Refused(f"'{mid}' is part of Kinetic: switch it off instead (kinetic {mid} disable)")
    users = [o for o, x in mods.items() if needs(x, mid)]
    if users and not force:
        raise Refused(f"{', '.join(users)} need{'s' if len(users) == 1 else ''} {mid}: remove "
                      f"{'it' if len(users) == 1 else 'them'} first, or add --force")
    if not confirm(f"Remove {m['name']} ({mid}) and delete {m['dir']}?", yes):
        raise Refused("not removed")
    env = dict(os.environ, KINETIC_HOME=KINETIC_HOME, KINETIC_MODULE=mid, KINETIC_MODULE_DIR=m["dir"])
    subprocess.run([os.path.join(m["dir"], "module.sh"), "disable"], env=env, capture_output=True, timeout=60)
    if "uninstall" in m["hooks"]:
        run_hook(m["dir"], mid, "uninstall")
    shutil.rmtree(m["dir"])
    # dependencies it brought that nothing needs now (or uses: an optional requirement keeps one too)
    left = installed()

    def wanted(o):
        return any(r["id"] == o for y in left.values() for r in y["requires"])

    return [o for o, x in left.items()
            if not x["builtin"] and (x["record"] or {}).get("requiredBy") and not wanted(o)]


def switch_on(done, skip):
    """You installed it to use it: the requested module comes on (what it needs first)."""
    if skip or not done:
        return ""
    mid = done[-1]  # dependencies come first, the requested module last
    env = dict(os.environ, KINETIC_HOME=KINETIC_HOME, KINETIC_YES="1")
    r = subprocess.run([os.path.join(KINETIC_HOME, "kinetic"), mid, "enable"],
                       env=env, capture_output=True, text=True, timeout=120)
    if r.returncode:
        tail = (r.stderr.strip().splitlines() or ["it did not say why"])[-1]
        return f"; switching {mid} on did not work: {tail}"
    return f"; {mid} is on"


# ---------- command line ----------

def main(argv):
    args = [a for a in argv[1:] if a not in ("--yes", "-y", "--json", "--force", "--quick", "--no-enable")]
    flags = set(argv[1:]) - set(args)
    yes = "--yes" in flags or "-y" in flags or os.environ.get("KINETIC_YES") == "1"
    as_json = "--json" in flags
    cmd = args[0] if args else "help"
    try:
        if cmd == "list":
            rows = listing(with_active="--quick" not in argv)
            if as_json:
                print(json.dumps(rows))
            else:
                for r in rows:
                    state = {True: "on", False: "off", None: "?"}[r["active"]]
                    where = "" if r["builtin"] else f"  ({r['source'] or 'added'})"
                    print(f"  {r['id']:<10} {state:<4} {r['version']:<8} {r['summary']}{where}")
            return 0
        if cmd == "inspect" and len(args) == 2:
            plan = inspect(args[1])
            print(json.dumps(plan) if as_json else describe_plan(plan) + f"\n\nstaged in {plan['staging']}")
            return 0
        staged = len(args) == 3 and args[1] == "--staged"
        if cmd == "install" and (staged or len(args) == 2):
            stage = args[2] if staged else inspect(args[1])["staging"]
            done = install_staged(stage, yes)
            print("installed: " + ", ".join(done) + switch_on(done, "--no-enable" in flags))
            return 0
        if cmd == "remove" and len(args) == 2:
            spare = remove(args[1], yes, "--force" in flags)
            unused = f"; added only for it, now unused: {', '.join(spare)} (kinetic module remove <id>)"
            print(f"removed {args[1]}" + (unused if spare else ""))
            return 0
        if cmd == "update" and len(args) == 2:
            mods = installed()
            m = mods.get(args[1])
            if not m or m["builtin"] or not (m["record"] or {}).get("source"):
                raise Refused(f"{args[1]}: only modules added from a link or a folder update")
            plan = inspect(m["record"]["source"])
            done = install_staged(plan["staging"], yes)
            print("updated: " + ", ".join(done))
            return 0
        if cmd == "plan-enable" and len(args) == 2:
            print("\n".join(plan_enable(args[1])))
            return 0
        if cmd == "plan-disable" and len(args) == 2:
            users = plan_disable(args[1])
            if users:  # nothing at all when none: an empty line would read as one
                print("\n".join(users))
            return 0
        if cmd == "unpack" and len(args) == 4 and args[1] in ("zip", "tar"):  # unpack_archive's own process
            unpack_here(args[1], args[2], args[3])
            return 0
        if cmd == "validate" and len(args) == 2:
            d = os.path.abspath(args[1])
            m = load_manifest(d, builtin=d.startswith(BUILTIN + "/"))
            need = [r["id"] for r in m["requires"] if not r["optional"]]
            uses = [r["id"] for r in m["requires"] if r["optional"]]
            print(f"{m['id']}: ok ({m['name']} {m['version']}, needs {', '.join(need) or 'nothing'}"
                  + (f", uses {', '.join(uses)} if there" if uses else "") + ")")
            return 0
    except Refused as e:
        print(f"{REFUSAL}{e}", file=sys.stderr)
        return 1
    if cmd == "help":
        print(__doc__)
        return 0
    print(__doc__.split("\n\n")[1], file=sys.stderr)  # the usage
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
