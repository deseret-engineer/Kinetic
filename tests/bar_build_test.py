#!/usr/bin/env python3
"""The bar build (modules/bar/build.py): the pill's hooks on this Omarchy's bar and on
rewrites of it they must survive, what is left out when a part no longer fits, and
`--sync`: rebuild only on a change, keep the previous build when the core does not fit,
notify once. Builds into a scratch folder; the live kinetic.bar and state are not touched."""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "modules/bar"))
import build as B  # noqa: E402

STOCK = os.path.join(os.environ.get("OMARCHY_PATH") or "/usr/share/omarchy", "shell/plugins/bar")
if not os.path.isfile(os.path.join(STOCK, "Bar.qml")):
    print("bar build: no Omarchy bar on this machine, skipped")
    sys.exit(0)
TEXT = open(os.path.join(STOCK, "Bar.qml"), encoding="utf-8").read()
failures = []


def fail(msg):
    failures.append(msg)
    print("FAIL:", msg)


def check(src, label, missing=()):
    res = B.patch(src)
    if res.failed:
        fail(f"{label}: the core does not apply: {res.problems}")
        return None
    if sorted(res.missing) != sorted(missing):
        fail(f"{label}: left out {res.missing}, expected {list(missing)}: {res.problems}")
    err = B.parse_error(res.text)
    if err:
        fail(f"{label}: the result does not parse: {err}")
    for piece, n in (("PillContent {", 1), ("PillGlass {", 1), ("function baseThicknessFor(", 1),
                     ('import "KineticEnv.js" as KineticEnv', 1), ("readonly property bool pill:", 1),
                     ("PillIslands {", 0 if "islands" in missing else 2)):
        if res.text.count(piece) != n:
            fail(f"{label}: {piece!r} {res.text.count(piece)} times, expected {n}")
    want = "false" if "islands" in missing else "true"
    if f"readonly property bool pillIslandsBuilt: {want}" not in res.text:
        fail(f"{label}: pillIslandsBuilt is not {want}")
    if B.ISLANDS_FLAG in res.text:
        fail(f"{label}: the islands placeholder is left in")
    return res


# ---- this Omarchy's bar takes every part ----
res = check(TEXT, "this Omarchy's bar")
if res and os.environ.get("WAYLAND_DISPLAY") and shutil.which("quickshell"):
    tmp = tempfile.mkdtemp()
    try:
        B.assemble(STOCK, tmp, res.text)
        err = B.compile_error(os.path.join(tmp, "Bar.qml"))
        if err:
            fail(f"the shell does not compile the built bar: {err}")
        # and the compile check does catch what parsing lets through
        with open(os.path.join(tmp, "Bar.qml"), "w", encoding="utf-8") as f:
            f.write(res.text.replace("  strip: barStrip\n", "  strip: barStrip\n  notAProperty: 1\n", 1))
        if not B.compile_error(os.path.join(tmp, "Bar.qml")):
            fail("the compile check passed a bar that sets a property its type does not have")
    finally:
        shutil.rmtree(tmp)


# ---- rewrites upstream may well make: every part still applies ----
def block_lines(text, block_type, edit):
    """edit(lines of each `block_type {` ... closing brace) -> new lines."""
    out, lines, i = [], text.split("\n"), 0
    while i < len(lines):
        m = re.match(r"^(\s*)" + block_type + r" \{$", lines[i])
        if not m:
            out.append(lines[i])
            i += 1
            continue
        j = i + 1
        while not re.match("^" + m.group(1) + r"\}$", lines[j]):
            j += 1
        out += edit(lines[i:j + 1], m.group(1))
        i = j + 1
    return "\n".join(out)


def add_first(prop):
    return lambda ls, ind: [ls[0], ind + "  " + prop] + ls[1:]


def swap_window_pool(ls, ind):
    w = [k for k, l in enumerate(ls) if l.strip().startswith("window:")]
    p = [k for k, l in enumerate(ls) if l.strip().startswith("pool:")]
    if w and p:
        ls = list(ls)
        ls[w[0]], ls[p[0]] = ls[p[0]], ls[w[0]]
    return ls


mutations = {
    "indented by four": lambda t: re.sub(r"(?m)^((?:  )+)", lambda m: m.group(1) * 2, t),
    "indented with tabs": lambda t: re.sub(r"(?m)^((?:  )+)", lambda m: "\t" * (len(m.group(1)) // 2), t),
    "without comments": lambda t: re.sub(r"(?m)^[ \t]*//[^\n]*\n", "", t),
    "with new comments": lambda t: re.sub(r"(?m)^([ \t]*)([A-Z]\w* \{)$",
                                          lambda m: f"{m.group(1)}// it's {{ new }} \"here\" /* or */\n{m.group(1)}{m.group(2)}", t),
    "the 4.6rc1 look line": lambda t: t.replace('config.transparent === false ? "opaque" : "none"',
                                                'config.transparent === true ? "none" : "opaque"'),
    "no look line at all": lambda t: re.sub(r"(?m)^\s*var look = config\.background[^\n]*\n", "    var look = \"opaque\"\n", t),
    "new properties first": lambda t: block_lines(block_lines(block_lines(block_lines(block_lines(t,
        "LeftModules", add_first('objectName: "start"')), "RightModules", add_first('objectName: "end"')),
        "CenterModules", add_first('objectName: "center"')), "Loader", add_first('objectName: "loader"')),
        "CenterSections", add_first('objectName: "sections"')),
    "lines in another order": lambda t: block_lines(block_lines(t, "LeftModules", swap_window_pool), "RightModules", swap_window_pool),
    "other margins": lambda t: t.replace("Margin: Style.space(8)", "Margin: Style.space(10)"),
    "a parameter renamed": lambda t: t.replace("function thicknessFor(screen) {\n    if (root.vertical || !screen)",
                                               "function thicknessFor(s) {\n    var screen = s\n    if (root.vertical || !screen)"),
    "the right section without its id": lambda t: t.replace("rightModules.left", "parent.horizontalCenter")
                                                   .replace("          id: rightModules\n", ""),
}
for label, mutate in mutations.items():
    src = mutate(TEXT)
    if src == TEXT:
        fail(f"{label}: the mutation changed nothing (the test needs updating for this Omarchy)")
        continue
    r = check(src, label)
    if r and label == "other margins" and r.text.count("root.pillIslandInset : (Style.space(10))") != 4:
        fail("other margins: the islands margins do not keep Omarchy's own value")
    if r and label == "new properties first" and "visible: !root.pill" not in r.text:
        fail("new properties first: the strip background is not hidden under the pill")

# the strip background's own visible stays, under the pill's
r = check(re.sub(r"(?m)^(\s*)(color: root\.transparent \?)", r"\1visible: root.barShown\n\1\2", TEXT, count=1), "a visible of its own")
if r and "visible: !root.pill && (root.barShown)" not in r.text:
    fail("a visible of its own: not combined with the pill's")

# ---- a part gone: built without it ----
check(TEXT.replace("pool: verticalPool", "pool: otherPool"), "no vertical sections", missing=["islands"])
check(TEXT.replace('"omarchy-bar background cycle"', '"omarchy-bar background next"'), "no background cycle", missing=["cycle"])

# ---- the core gone, or a name the pill adds already taken: nothing is built ----
for label, src, needle in (
    ("no bar strip", TEXT.replace("id: barStrip", "id: barTrack").replace("barStrip.", "barTrack."), "barStrip"),
    ("a brace too many", TEXT.replace("  id: root\n", "  id: root\n  }\n", 1), "braces"),
    ("pill taken", TEXT.replace("  id: root\n", "  id: root\n  property bool pill: true\n", 1), "pill"),
    ("no thicknessFor", re.sub(r"function thicknessFor\(", "function sizeFor(", TEXT), "thicknessFor"),
):
    res = B.patch(src)
    if not res.failed:
        fail(f"{label}: built anyway")
    elif not any(needle in p for p in res.problems):
        fail(f"{label}: the problem does not say what: {res.problems}")

# ---- a bar that only compiles without a feature: built with the core alone ----
real = B.compile_error
B.compile_error = lambda path: "Type PillIslands unavailable" if "PillIslands {" in open(path).read() else None
try:
    tmp = tempfile.mkdtemp()
    res = B.patch(TEXT)
    B.assemble(STOCK, tmp, res.text)
    res = B.compiled(tmp, TEXT, res)
    if res.failed or sorted(res.missing) != ["cycle", "islands"] or "PillIslands {" in open(os.path.join(tmp, "Bar.qml")).read():
        fail(f"compile fallback: expected the core alone, got {res.status} {res.missing}")
    shutil.rmtree(tmp)
finally:
    B.compile_error = real

# ---- --sync and --status, in a scratch folder ----
work = tempfile.mkdtemp()
try:
    stock = os.path.join(work, "stock")
    shutil.copytree(STOCK, stock)
    out = os.path.join(work, "plugins", "kinetic.bar")
    os.makedirs(os.path.join(work, "bin"))
    notes = os.path.join(work, "notified")
    with open(os.path.join(work, "bin", "notify-send"), "w") as f:
        f.write(f'#!/bin/sh\necho "$*" >> "{notes}"\n')
    os.chmod(os.path.join(work, "bin", "notify-send"), 0o755)
    env = dict(os.environ, XDG_STATE_HOME=os.path.join(work, "state"), PATH=os.path.join(work, "bin") + ":" + os.environ["PATH"])

    def run(*args):
        r = subprocess.run([sys.executable, os.path.join(ROOT, "modules/bar/build.py"), "--stock", stock, "--out", out, *args],
                           env=env, capture_output=True, text=True)
        return r.returncode, r.stdout + r.stderr

    def status():
        return json.loads(run("--status", "--json")[1])

    def notified():
        return open(notes).read().count("\n") if os.path.exists(notes) else 0

    def set_bar(text):
        with open(os.path.join(stock, "Bar.qml"), "w", encoding="utf-8") as f:
            f.write(text)

    code, msg = run("--sync", "--notify")
    if code or not os.path.isfile(os.path.join(out, "Bar.qml")) or status()["status"] != "ok":
        fail(f"sync with nothing built: {code} {msg}")
    built = os.stat(os.path.join(out, "Bar.qml")).st_mtime_ns
    code, msg = run("--sync", "--notify")
    if code or "up to date" not in msg or os.stat(os.path.join(out, "Bar.qml")).st_mtime_ns != built:
        fail(f"sync when current rebuilt: {msg}")

    set_bar(TEXT + "\n// an update\n")
    if status()["status"] != "stale":
        fail(f"status after Omarchy's bar changed: {status()}")
    code, msg = run("--sync", "--notify")
    if code or "an update" not in open(os.path.join(out, "Bar.qml")).read():
        fail(f"sync after Omarchy's bar changed did not rebuild: {msg}")

    good = open(os.path.join(out, "Bar.qml")).read()
    set_bar(TEXT.replace("id: barStrip", "id: barTrack"))
    code, msg = run("--sync", "--notify")
    if code != 1 or open(os.path.join(out, "Bar.qml")).read() != good:
        fail(f"a core that does not fit replaced the previous build: {code} {msg}")
    if status()["status"] != "failed" or notified() != 1:
        fail(f"a core that does not fit: status {status()['status']}, {notified()} notifications")
    code, msg = run("--sync", "--notify")
    if code != 1 or notified() != 1:
        fail(f"the same failure again: {notified()} notifications (one is enough)")

    set_bar(TEXT.replace("pool: verticalPool", "pool: otherPool"))
    code, msg = run("--sync", "--notify")
    s = status()
    if code or s["status"] != "partial" or s["missing"] != ["islands"] or notified() != 2:
        fail(f"a part that does not fit: {code} {s} {notified()} notifications: {msg}")
    if "pillIslandsBuilt: false" not in open(os.path.join(out, "Bar.qml")).read():
        fail("a part that does not fit: the built bar still says it has islands")

    left = [n for n in os.listdir(os.path.join(work, "plugins")) if n != "kinetic.bar"]
    if left:
        fail(f"builds left {left} beside kinetic.bar")
    if json.load(open(os.path.join(out, "manifest.json")))["id"] != "kinetic.bar":
        fail("the built manifest's id is not kinetic.bar")
finally:
    shutil.rmtree(work)

if failures:
    sys.exit(f"bar build: {len(failures)} failed")
print(f"bar build: every part fits this Omarchy's bar and {len(mutations)} rewrites of it; "
      "a part that does not is left out, a core that does not keeps the previous build")
