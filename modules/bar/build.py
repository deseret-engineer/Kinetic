#!/usr/bin/env python3
"""Build the kinetic.bar shell plugin from Omarchy's stock bar.

Kinetic does not keep a frozen copy of the 3,600-line stock bar. It copies the
bar that ships with the installed Omarchy and hooks the pill into Bar.qml. The
pill itself lives in separate files (qml/) that are copied beside it. After an
Omarchy update, rebuilding picks up every upstream change.

The hooks find their places by what the bar is made of, not by its exact text:
an object by its type and a property that tells it apart (the LeftModules with
`pool: horizontalPool`, the Item with `id: barStrip`), a line by how it starts
(`function thicknessFor(`), whatever the indentation, comments, line order or
other properties around them. Values they change keep Omarchy's own (a margin
becomes "the island inset with islands, else what Omarchy had"), and they check
that the names the pill reads are still there and that the names it adds are
not taken. So most upstream rewrites leave them working.

When one does not fit:
  - an optional feature (islands, the double-click cycle) is left out and the
    bar is built without it: islands draw one capsule, a double-click cycles
    Omarchy's own backgrounds;
  - a core hook keeps the previous build in place, untouched.
The result must also parse (qmlformat) before it replaces the previous build.

    build.py [--stock DIR] [--out DIR]   build (always)
    build.py --check [--strict]          only check; --strict also fails on a missing feature
    build.py --sync [--notify]           build only if Omarchy's bar or Kinetic changed since the last build;
                                         --notify: a desktop notification when the bar cannot be built whole
    build.py --status [--json]           is kinetic.bar current, and whole?
    build.py --env DIR                   only write KineticEnv.js and schema.js into DIR (for the panel)
"""
import argparse
import bisect
import contextlib
import fcntl
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import textwrap
import time
import urllib.parse

HERE = os.path.dirname(os.path.abspath(__file__))
KINETIC = os.path.dirname(os.path.dirname(HERE))
HOME = os.path.expanduser("~")
OMARCHY = os.environ.get("OMARCHY_PATH") or "/usr/share/omarchy"
STATE_DIR = os.path.join(os.environ.get("XDG_STATE_HOME") or os.path.join(HOME, ".local/state"), "kinetic")
STATE_FILE = os.path.join(STATE_DIR, "bar.json")


class HookError(Exception):
    pass


# ---------------------------------------------------------------------------
# Reading QML: where its objects are. Enough structure for the hooks, no more:
# braces in code (not in strings or comments) paired up, and each object's own
# lines (the ones not inside a nested object or function body).
# ---------------------------------------------------------------------------

_CODE = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|`(?:\\.|[^`\\])*`|[{}]', re.S)


def _strip_comment(line):
    """The line without a trailing // comment (one inside a string stays)."""
    for m in _CODE.finditer(line):
        if m.group().startswith("//"):
            return line[:m.start()].rstrip()
    return line


def indented(snippet, indent):
    lines = textwrap.dedent(snippet).strip("\n").split("\n")
    return "".join((indent + l if l.strip() else "") + "\n" for l in lines)


class Block:
    """One object (or component) in the text as it is now: its header line and braces."""

    def __init__(self, q, open_):
        t = q.text
        self.q, self.open, self.close = q, open_, q.pairs[open_]
        self.start = t.rfind("\n", 0, open_) + 1
        self.indent = re.match(r"[ \t]*", t[self.start:open_]).group()
        nl = t.find("\n", self.close)
        self.end = len(t) if nl < 0 else nl + 1

    def children(self):
        """(open, close) of the braces directly inside this block."""
        out, until = [], -1
        for o in self.q.opens_between(self.open, self.close):
            if o > until:
                c = self.q.pairs[o]
                out.append((o, c))
                until = c
        return out

    def own_lines(self):
        """(start, end, stripped text) of each line of this block not inside a nested one."""
        t, out = self.q.text, []
        kids, k = self.children(), 0
        pos = self.open + 1
        while pos < self.close:
            nl = t.find("\n", pos, self.close)
            end = self.close if nl < 0 else nl
            while k < len(kids) and kids[k][1] < pos:
                k += 1
            inside = k < len(kids) and kids[k][0] < pos <= kids[k][1]
            s = t[pos:end].strip()
            if not inside and s and not s.startswith(("//", "/*", "*")):
                out.append((pos, end, s))
            pos = end + 1
        return out

    def own_indent(self):
        """The indentation of its own lines (the first one that starts a line)."""
        t = self.q.text
        for s, e, _ in self.own_lines():
            if s > 0 and t[s - 1] == "\n":
                return re.match(r"[ \t]*", t[s:e]).group()
        return self.indent + "  "


# Any object header: `Item {`, `Quickshell.PanelWindow {`, `component BarPanel: PanelWindow {`.
ANY = r"(?:component\s+\w+\s*:\s*)?[A-Z][\w.]*"


class Sel:
    """Finds one block, afresh each time (the text changes as hooks apply):
    of a type, with own lines matching every pattern in `has`, inside `within`
    (directly inside it with `direct`)."""

    def __init__(self, what, type_, has=(), within=None, direct=False):
        self.what, self.within, self.direct = what, within, direct
        self.rx = re.compile(r"^[ \t]*(?:" + type_ + r")[ \t]*\{", re.M)
        self.has = [re.compile(h) for h in has]
        # a quick look first: only blocks whose text has every pattern somewhere get their own lines read
        self.near = [re.compile(r"(?m)^[ \t]*(?:" + h + ")") for h in has]

    def all(self, q):
        lo, hi, parent = 0, len(q.text), None
        if self.within:
            parent = self.within.find(q)
            lo, hi = parent.open + 1, parent.close
        direct = {o for o, _ in parent.children()} if parent and self.direct else None
        found = []
        for m in self.rx.finditer(q.text, lo, hi):
            o = m.end() - 1
            if o not in q.pairs or (direct is not None and o not in direct):
                continue
            if not all(n.search(q.text, o, q.pairs[o]) for n in self.near):
                continue
            b = Block(q, o)
            lines = [s for _, _, s in b.own_lines()]
            if all(any(h.match(s) for s in lines) for h in self.has):
                found.append(b)
        return found

    def find(self, q):
        found = self.all(q)
        if len(found) != 1:
            raise HookError(f"{'no' if not found else len(found)} {self.what} (expected one)")
        return found[0]


class RootSel(Sel):
    def __init__(self):
        self.what = "root object"

    def find(self, q):
        if not q.opens:
            raise HookError("no root object")
        return Block(q, q.opens[0])


ROOT = RootSel()


class Qml:
    def __init__(self, text):
        self.text = text
        self._pairs = None

    @property
    def pairs(self):
        if self._pairs is None:
            pairs, stack = {}, []
            for m in _CODE.finditer(self.text):
                tok = m.group()
                if tok == "{":
                    stack.append(m.start())
                elif tok == "}":
                    if not stack:
                        raise HookError("its braces do not pair up (a '}' too many)")
                    pairs[stack.pop()] = m.start()
            if stack:
                raise HookError("its braces do not pair up (a '{' left open)")
            self._pairs = pairs
            self._opens = sorted(pairs)
        return self._pairs

    @property
    def opens(self):
        self.pairs
        return self._opens

    def opens_between(self, lo, hi):
        o = self.opens
        return o[bisect.bisect_right(o, lo):bisect.bisect_left(o, hi)]

    def replace(self, start, end, new):
        self.text = self.text[:start] + new + self.text[end:]
        self._pairs = None

    def insert(self, pos, new):
        self.replace(pos, pos, new)

    # ---- lookups ----

    def own_line(self, sel, pattern):
        """(start, end, match) of the one own line of sel's block matching pattern, or None."""
        rx = re.compile(pattern)
        hits = [(s, e, rx.match(line)) for s, e, line in sel.find(self).own_lines() if rx.match(line)]
        if len(hits) > 1:
            raise HookError(f"{sel.what}: {len(hits)} lines like `{pattern}` (expected one)")
        return hits[0] if hits else None

    def code_lines(self, pattern):
        """(start, end, match) of every line anywhere that matches pattern (comment lines skipped)."""
        rx, out, pos = re.compile(pattern), [], 0
        t = self.text
        while pos < len(t):
            nl = t.find("\n", pos)
            end = len(t) if nl < 0 else nl
            s = t[pos:end].strip()
            m = rx.match(s) if s and not s.startswith(("//", "/*", "*")) else None
            if m:
                out.append((pos, end, m))
            pos = end + 1
        return out

    # ---- checks ----

    def need_props(self, sel, *names):
        """The block declares each property (the pill reads them)."""
        lines = [s for _, _, s in sel.find(self).own_lines()]
        for n in names:
            rx = re.compile(r"(?:(?:readonly|required|default)\s+)*property\s+[\w.<>]+\s+" + re.escape(n) + r"\b")
            if not any(rx.match(s) for s in lines):
                raise HookError(f"{sel.what} has no property {n}")

    def need_ids(self, sel, *ids):
        """The block (or something inside it) has each id (the pill's code refers to them)."""
        b = sel.find(self)
        body = self.text[b.open:b.close]
        for i in ids:
            if not re.search(r"\bid\s*:\s*" + re.escape(i) + r"\b", body):
                raise HookError(f"{sel.what} has no id {i}")

    def need_free(self, sel, snippet):
        """None of the names the snippet declares is taken already in that block."""
        names = set(re.findall(r"property\s+[\w.<>]+\s+(\w+)", snippet)) | set(re.findall(r"function\s+(\w+)\s*\(", snippet))
        for _, _, s in sel.find(self).own_lines():
            m = re.match(r"(?:(?:readonly|required|default)\s+)*property\s+[\w.<>]+\s+(\w+)|function\s+(\w+)\s*\(", s)
            if m and (m.group(1) or m.group(2)) in names:
                raise HookError(f"{sel.what} already has a {m.group(1) or m.group(2)} of its own")

    # ---- edits ----

    def add_inside(self, sel, snippet, after=None, required=True):
        """The snippet's lines as the block's own: after its own line matching `after`
        (if there is none: an error when required, else first), or first."""
        b = sel.find(self)
        pos = None
        if after:
            hit = self.own_line(sel, after)
            if hit:
                if self.text[hit[1]:hit[1] + 1] != "\n":
                    raise HookError(f"{sel.what}: more after `{hit[2].group()}` on its line")
                pos = hit[1] + 1
            elif required:
                raise HookError(f"{sel.what} has no line like `{after}`")
        if pos is None:
            nl = self.text.find("\n", b.open)
            if nl < 0 or nl > b.close:
                raise HookError(f"{sel.what} is written on one line")
            pos = nl + 1
        self.insert(pos, indented(snippet, b.own_indent()))

    def add_before(self, sel, snippet):
        """The snippet as the block's sibling, just before it (so drawn under it)."""
        b = sel.find(self)
        self.insert(b.start, indented(snippet, b.indent) + "\n")

    def wrap(self, sel, head, tail="}"):
        """The block moved inside a new one: head, the block indented, tail."""
        b = sel.find(self)
        step = "\t" if "\t" in b.indent else "  "
        body = "".join(step + l if l.strip() else l for l in self.text[b.start:b.end].splitlines(True))
        if not body.endswith("\n"):
            body += "\n"
        self.replace(b.start, b.end, indented(head, b.indent) + body + b.indent + tail + "\n")

    def ensure_id(self, sel, wanted):
        """The block's id: its own, or `wanted`, given to it."""
        hit = self.own_line(sel, r"id\s*:\s*(\w+)\s*;?$")
        if hit:
            return hit[2].group(1)
        if re.search(r"\bid\s*:\s*" + re.escape(wanted) + r"\b", self.text):
            raise HookError(f"the id {wanted} is taken")
        self.add_inside(sel, f"id: {wanted}")
        return wanted

    def set_prop(self, sel, name, value, add=False):
        """The block's own `name: <old>` becomes `name: value(old)` (value(None) added, with add)."""
        hit = self.own_line(sel, re.escape(name) + r"\s*:\s*(.*?)$")
        if not hit:
            if not add:
                raise HookError(f"{sel.what} has no {name}")
            self.add_inside(sel, f"{name}: {value(None)}")
            return
        s, e, m = hit
        old = _strip_comment(m.group(1)).rstrip(";").strip()
        if not old or old.endswith("{") or any(old.count(a) != old.count(b) for a, b in ("()", "[]")):
            raise HookError(f"{sel.what}: its {name} goes on past its line")
        lead = re.match(r"[ \t]*", self.text[s:e]).group()
        self.replace(s, e, f"{lead}{name}: {value(old)}")

    def replace_line(self, what, pattern, make, within=None):
        """The one line matching pattern (an own line of `within`, else anywhere) replaced by make(match)."""
        if within:
            hit = self.own_line(within, pattern)
            hits = [hit] if hit else []
        else:
            hits = self.code_lines(pattern)
        if len(hits) != 1:
            raise HookError(f"{'no' if not hits else len(hits)} {what} (expected one)")
        s, e, m = hits[0]
        lead = re.match(r"[ \t]*", self.text[s:e]).group()
        self.replace(s, e + 1 if self.text[e:e + 1] == "\n" else e, indented(make(m), lead))


# ---------------------------------------------------------------------------
# The hooks, by feature. A feature applies whole or not at all; the core must.
# ---------------------------------------------------------------------------

FEATURES = [
    ("core", None),
    ("islands", "the islands shape draws one capsule"),
    ("cycle", "double-clicking the bar cycles Omarchy's backgrounds only"),
]
HOOKS = []  # (feature, name, function)


def hook(feature, name):
    def add(fn):
        HOOKS.append((feature, name, fn))
        return fn
    return add


ISLANDS_FLAG = "__KINETIC_ISLANDS_BUILT__"

ROOT_PROPS = '''
// ---- Kinetic: the pill background (bar.background "pill", options in bar.pill) ----
// From the bar config the shell hands every bar, with the options and defaults
// of Kinetic's schema.json (KineticEnv.SCHEMA).
readonly property var pillBarConfig: barConfig && typeof barConfig === "object" && !Array.isArray(barConfig) ? barConfig : ({})
readonly property bool pill: pillBarConfig.background === "pill"
readonly property var pillConfig: KineticSchema.normalize(pillBarConfig.pill, KineticEnv.SCHEMA)
// Whether this build has the islands: left out when this Omarchy's bar no
// longer has the places they hook into (kinetic bar status says so).
readonly property bool pillIslandsBuilt: __KINETIC_ISLANDS_BUILT__
readonly property bool pillIslands: pill && pillIslandsBuilt && pillConfig.shape === "islands"
// Space the strip gains around the widgets in pill mode, across the bar.
readonly property int pillOuterEdge: pill ? pillConfig.margin + pillConfig.padding : 0
readonly property int pillInnerEdge: pill ? pillConfig.padding + pillConfig.gap : 0
readonly property real pillCrossSize: barSize + 2 * pillConfig.padding
readonly property real pillRadius: pillConfig.radius === "full" ? pillCrossSize / 2 : Math.min(pillConfig.radius, pillCrossSize / 2)
// How far the widgets sit in from a capsule's rounded end.
readonly property real pillEndInset: Math.round(pillRadius * 0.6)
readonly property real pillIslandInset: pillConfig.islandPadding + Math.round(pillRadius * 0.35)

// Glass. While Kinetic's wallpaper engine is drawing, it bends the real
// pixels behind the pill (PillGlass sends it the capsules); otherwise
// Hyprland blurs behind the bar.
property string wallSignal: ""
readonly property bool wallShowing: wallSignal.indexOf("on") === 0
readonly property bool pillClear: pill && pillConfig.opacity < 1
readonly property bool engineGlass: pillClear && (pillConfig.glass === "wallpaper" || (pillConfig.glass === "auto" && wallShowing))
readonly property bool hyprBlur: pillClear && !engineGlass && (pillConfig.glass === "auto" || pillConfig.glass === "blur")
readonly property string pillBlurKey: hyprBlur ? "on " + pillConfig.blurThreshold.toFixed(3) : "off"
property string pillSyncedBlur: ""
// Startup settles first (config injected, engine signal read), so the
// toggle is written once instead of flapping through Hyprland reloads.
property bool pillBlurReady: false
onPillBlurKeyChanged: if (pillBlurReady) syncPillBlur()
Timer {
  interval: 800
  running: true
  onTriggered: { root.pillBlurReady = true; root.syncPillBlur() }
}

function syncPillBlur() {
  if (pillBlurKey === pillSyncedBlur) return
  pillSyncedBlur = pillBlurKey
  Quickshell.execDetached([KineticEnv.BLUR].concat(pillBlurKey.split(" ")))
}

FileView {
  path: KineticEnv.WALL_SIGNAL
  blockLoading: true
  watchChanges: true
  printErrors: false
  onFileChanged: reload()
  onLoaded: root.wallSignal = text().trim()
  onLoadFailed: root.wallSignal = ""
}
// ---- end of Kinetic's pill properties ----
'''

THICKNESS = '''
function thicknessFor({p}) {{
  return baseThicknessFor({p}) + root.pillOuterEdge + root.pillInnerEdge
}}

// The stock thickness; the pill adds its margins on top (Kinetic).
function baseThicknessFor({p}) {{
'''

PILL_GLASS = '''
// Kinetic: tells the wallpaper engine where this screen's capsules are.
PillGlass {
  id: pillGlass
  bar: root
  screenName: barWindow.screen ? barWindow.screen.name : ""
}
'''

PILL_CONTENT = '''
// Kinetic: the widgets sit inside the pill.
PillContent {
  bar: root
  strip: barStrip
  glass: pillGlass

'''

ISLANDS = '''
// Kinetic: one capsule behind each group of widgets (the islands shape).
PillIslands {{
  anchors.fill: parent
  bar: root
  glass: pillGlass
  startList: {start}
  endList: {end}
  centerGroup: {center}
}}
'''

SECTIONS_EXTENT = '''
// Kinetic: the whole center group's extent in the parent, for the pill islands.
readonly property real pillBoxStart: root.vertical ? y + centerBox.y : x + centerBox.x
readonly property real pillGroupStart: pillBoxStart - (beginList.visible ? (root.vertical ? beginList.height : beginList.width) : 0)
readonly property real pillGroupEnd: pillBoxStart + (root.vertical ? centerBox.height : centerBox.width)
  + (endList.visible ? (root.vertical ? endList.height : endList.width) : 0)
readonly property bool pillHasContent: active && pillGroupEnd - pillGroupStart > 0.5
'''

MODULES_EXTENT = '''
// Kinetic: the center group's extent, for the pill islands.
readonly property real pillGroupStart: (root.vertical ? y : x) + {s}.pillGroupStart
readonly property real pillGroupEnd: (root.vertical ? y : x) + {s}.pillGroupEnd
readonly property bool pillHasContent: {s}.pillHasContent
'''

CYCLE = '''
// Kinetic: the pill joins the cycle after opaque: clear, glassy, opaque, pill.
if (root.pill) {call}("omarchy-bar background none")
else if (!root.glassy && !root.requestedTransparent) Quickshell.execDetached([KineticEnv.KINETIC, "bar", "on"])
else {call}("omarchy-bar background cycle")
'''

WINDOW = Sel("bar window (the one with id: barWindow)", ANY, has=[r"id\s*:\s*barWindow\b"])
STRIP = Sel("bar strip (the Item with id: barStrip)", ANY, has=[r"id\s*:\s*barStrip\b"], within=WINDOW)


@hook("core", "imports")
def _imports(q):
    root = ROOT.find(q)
    head = q.text[:root.start]
    if re.search(r"\bas\s+(KineticSchema|KineticEnv)\b", head):
        raise HookError("the bar already imports something as KineticSchema or KineticEnv")
    imports = list(re.finditer(r"(?m)^import\s[^\n]*\n", head))
    if not imports:
        raise HookError("no imports before the root object")
    q.insert(imports[-1].end(), 'import "schema.js" as KineticSchema\nimport "KineticEnv.js" as KineticEnv\n')


@hook("core", "root properties")
def _root_props(q):
    q.need_props(ROOT, "barConfig", "barSize", "vertical", "position", "barHidden", "barForeground", "background")
    q.need_free(ROOT, ROOT_PROPS)
    q.add_inside(ROOT, ROOT_PROPS, after=r"id\s*:\s*root\s*;?$")


@hook("core", "thickness")
def _thickness(q):
    q.need_free(ROOT, "function baseThicknessFor(")
    q.replace_line("function thicknessFor(screen) in the root object",
                   r"function\s+thicknessFor\s*\(\s*(\w+)\s*\)\s*\{$",
                   lambda m: THICKNESS.format(p=m.group(1)), within=ROOT)


@hook("core", "glass per screen")
def _glass(q):
    q.add_inside(WINDOW, PILL_GLASS, after=r"id\s*:\s*barWindow\b")


@hook("core", "strip background")
def _strip_background(q):
    bg = Sel("background Rectangle of the bar strip (color: root.transparent ...)", r"Rectangle",
             has=[r"color\s*:.*\broot\.(?:transparent|glassBackground)\b"], within=STRIP, direct=True)
    q.set_prop(bg, "visible", lambda old: "!root.pill" if old is None else f"!root.pill && ({old})", add=True)


@hook("core", "widgets inside the pill")
def _content(q):
    loader = Sel("Loader of the bar's widgets in the strip (sourceComponent: ... horizontalBar)", r"Loader",
                 has=[r"sourceComponent\s*:.*\bhorizontalBar\b"], within=STRIP, direct=True)
    q.wrap(loader, PILL_CONTENT)


def _island_margin(old):
    return f"root.pillIslands ? root.pillIslandInset : ({old})"


@hook("islands", "center group extent")
def _center_extent(q):
    sections = Sel("component CenterSections", r"component\s+CenterSections\s*:\s*[\w.]+")
    q.need_ids(sections, "centerBox", "beginList", "endList")
    q.need_props(sections, "active")
    q.need_free(sections, SECTIONS_EXTENT)
    q.add_inside(sections, SECTIONS_EXTENT, after=r"id\s*:", required=False)
    modules = Sel("component CenterModules", r"component\s+CenterModules\s*:\s*[\w.]+")
    inner = Sel("CenterSections inside CenterModules", r"CenterSections", within=modules, direct=True)
    sid = q.ensure_id(inner, "pillCenterSections")
    q.need_free(modules, MODULES_EXTENT)
    q.add_inside(modules, MODULES_EXTENT.format(s=sid), after=r"id\s*:", required=False)


@hook("islands", "islands (horizontal)")
def _islands_horizontal(q):
    pool = r"pool\s*:\s*horizontalPool\b"
    center = Sel("horizontal CenterModules (pool: horizontalPool)", r"CenterModules", has=[pool])
    left = Sel("horizontal LeftModules (pool: horizontalPool)", r"LeftModules", has=[pool])
    right = Sel("horizontal RightModules (pool: horizontalPool)", r"RightModules", has=[pool])
    beside = Sel("CenterSections beside the right section (pool: horizontalPool)", r"CenterSections", has=[pool])
    c = q.ensure_id(center, "pillHCenter")
    l = q.ensure_id(left, "pillHStart")
    r = q.ensure_id(right, "pillHEnd")
    group = c
    if beside.all(q):  # where a notch covers the middle, the center sections run on beside the right one
        q.need_props(WINDOW, "centerBesideRight")
        group = f"barWindow.centerBesideRight ? {q.ensure_id(beside, 'pillHBeside')} : {c}"
    q.set_prop(left, "anchors.leftMargin", _island_margin)
    q.set_prop(right, "anchors.rightMargin", _island_margin)
    q.add_before(center, ISLANDS.format(start=l, end=r, center=group))


@hook("islands", "islands (vertical)")
def _islands_vertical(q):
    pool = r"pool\s*:\s*verticalPool\b"
    center = Sel("vertical CenterModules (pool: verticalPool)", r"CenterModules", has=[pool])
    top = Sel("vertical LeftModules (pool: verticalPool)", r"LeftModules", has=[pool])
    bottom = Sel("vertical RightModules (pool: verticalPool)", r"RightModules", has=[pool])
    c = q.ensure_id(center, "pillVCenter")
    t = q.ensure_id(top, "pillVStart")
    b = q.ensure_id(bottom, "pillVEnd")
    q.set_prop(top, "anchors.topMargin", _island_margin)
    q.set_prop(bottom, "anchors.bottomMargin", _island_margin)
    q.add_before(center, ISLANDS.format(start=t, end=b, center=c))


@hook("cycle", "double-click cycle")
def _cycle(q):
    q.need_props(ROOT, "glassy", "requestedTransparent")
    q.replace_line('call of "omarchy-bar background cycle" on a line of its own',
                   r'([\w.]*execDetached)\(\s*"omarchy-bar background cycle"\s*\)\s*;?$',
                   lambda m: CYCLE.format(call=m.group(1)))


# ---------------------------------------------------------------------------
# Patching, checking, building
# ---------------------------------------------------------------------------

class Result:
    def __init__(self):
        self.text = None
        self.failed = False
        self.missing = []    # optional features left out
        self.problems = []   # why, hook by hook

    @property
    def status(self):
        return "failed" if self.failed else "partial" if self.missing else "ok"


def patch(stock_text, features=None):
    """Every feature that fits, applied to the stock Bar.qml. features: the optional ones to try (default all)."""
    q, res = Qml(stock_text), Result()
    try:
        q.pairs
    except HookError as e:
        res.failed, res.problems = True, [f"the stock Bar.qml: {e}"]
        return res
    for feature, _ in FEATURES:
        if feature != "core" and features is not None and feature not in features:
            res.missing.append(feature)
            continue
        before, errors = q.text, []
        for f, name, fn in HOOKS:
            if f == feature:
                try:
                    fn(q)
                except HookError as e:
                    errors.append(f"hook '{name}': {e}")
        if errors:
            q.text, q._pairs = before, None
            res.problems += errors
            if feature == "core":
                res.failed = True
                return res
            res.missing.append(feature)
    res.text = q.text.replace(ISLANDS_FLAG, "false" if "islands" in res.missing else "true")
    return res


def qmlformat():
    for c in ("/usr/lib/qt6/bin/qmlformat", shutil.which("qmlformat6"), shutil.which("qmlformat")):
        if c and os.access(c, os.X_OK):
            return c
    return None


def parse_error(text):
    """None if the QML parses (or there is no qmlformat to tell), else what qmlformat said."""
    exe = qmlformat()
    if not exe:
        return None
    fd, path = tempfile.mkstemp(suffix=".qml")
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as f:
            f.write(text)
        r = subprocess.run([exe, path], capture_output=True, text=True, timeout=60)
        return None if r.returncode == 0 else (r.stderr.strip().splitlines() or ["qmlformat failed"])[0]
    finally:
        os.unlink(path)


def patch_checked(stock_text):
    """patch(), and the result must parse: if it does not with every feature, the core alone."""
    res = patch(stock_text)
    if res.failed:
        return res
    err = parse_error(res.text)
    if err is None:
        return res
    core = patch(stock_text, features=[])
    if not core.failed and parse_error(core.text) is None:
        core.missing = [f for f, note in FEATURES if note]
        core.problems = res.problems + [f"the bar does not parse with {', '.join(f for f in core.missing if f not in res.missing)}: {err}"]
        return core
    res.failed, res.text = True, None
    res.problems.append(f"the patched Bar.qml does not parse: {err}")
    return res


def js_string(s):
    return json.dumps(s)


def env_js():
    """KineticEnv.js: this install's paths and the pill schema, for the bar and the panel."""
    def schema(path):
        with open(path, encoding="utf-8") as f:
            s = json.load(f)
        s.pop("//", None)
        return s

    config = os.environ.get("XDG_CONFIG_HOME") or os.path.join(HOME, ".config")
    state = os.environ.get("XDG_STATE_HOME") or os.path.join(HOME, ".local/state")
    bindir = os.environ.get("KINETIC_BIN") or os.path.join(HOME, ".local/bin")
    values = {
        "KINETIC": os.path.join(bindir, "kinetic"),
        "WALL": os.path.join(bindir, "kinetic-wall"),
        "BLUR": os.path.join(bindir, "kinetic-bar-blur"),
        "WALL_SIGNAL": os.path.join(state, "kinetic/signals/wall"),
        "PRESET_STATE": os.path.join(state, "kinetic/preset"),
        "UPDATE_STATE": os.path.join(state, "kinetic/update.json"),
        "SETTINGS_CONFIG": os.path.join(config, "kinetic/settings.json"),
        "MOTION_CONFIG": os.path.join(config, "kinetic/motion.json"),
    }
    lines = [".pragma library",
             "// Generated by Kinetic (modules/bar/build.py); do not edit. This install's paths and the option schemas."]
    lines += [f"var {k} = {js_string(v)}" for k, v in values.items()]
    lines.append(f"var SCHEMA = {json.dumps(schema(os.path.join(HERE, 'schema.json')), separators=(',', ':'))}")
    lines.append(f"var MOTION_SCHEMA = {json.dumps(schema(os.path.join(KINETIC, 'modules/motion/schema.json')), separators=(',', ':'))}")
    return "\n".join(lines) + "\n"


def write_env(dest):
    """The shared pieces a Kinetic shell plugin needs: KineticEnv.js and schema.js."""
    with open(os.path.join(dest, "KineticEnv.js"), "w", encoding="utf-8") as f:
        f.write(env_js())
    shutil.copy2(os.path.join(KINETIC, "lib", "schema.js"), dest)


def _digest(h, path, label):
    if os.path.isdir(path):
        files = []
        for d, dirs, names in os.walk(path):
            dirs[:] = sorted(x for x in dirs if x != "__pycache__")
            files += [os.path.join(d, n) for n in sorted(names)]
    else:
        files = [path]
    for p in files:
        h.update(f"{label}/{os.path.relpath(p, path)}\0".encode())
        with open(p, "rb") as f:
            h.update(f.read())
        h.update(b"\0")


def fingerprint(stock):
    """(stock, sources): Omarchy's bar folder, and that with all of Kinetic's that goes into a
    build (these hooks, the pill's QML, the schemas, the paths)."""
    s = hashlib.sha256()
    _digest(s, stock, "stock")
    h = hashlib.sha256(s.hexdigest().encode())
    _digest(h, os.path.abspath(__file__), "build.py")
    _digest(h, os.path.join(HERE, "qml"), "qml")
    _digest(h, os.path.join(KINETIC, "lib", "schema.js"), "schema.js")
    h.update(env_js().encode())
    return s.hexdigest(), h.hexdigest()


def built_manifest(out):
    try:
        with open(os.path.join(out, "manifest.json"), encoding="utf-8") as f:
            return json.load(f).get("kinetic") or {}
    except (OSError, ValueError):
        return None


def read_state():
    try:
        with open(STATE_FILE, encoding="utf-8") as f:
            s = json.load(f)
            return s if isinstance(s, dict) else {}
    except (OSError, ValueError):
        return {}


def write_state(state):
    os.makedirs(STATE_DIR, exist_ok=True)
    tmp = STATE_FILE + f".{os.getpid()}"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(state, f, indent=2)
        f.write("\n")
    os.replace(tmp, STATE_FILE)


@contextlib.contextmanager
def locked():
    """One build at a time: the app's check at the shell's start and Omarchy's post-update hook can meet."""
    run = os.environ.get("XDG_RUNTIME_DIR")
    d = os.path.join(run, "kinetic") if run and os.path.isdir(run) else STATE_DIR
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, "bar-build.lock"), "w") as f:
        fcntl.flock(f, fcntl.LOCK_EX)
        yield


CHECK_SHELL = '''import QtQuick
import Quickshell
// Kinetic's bar build: compile the bar it built, create nothing from it, quit.
ShellRoot {
  Timer {
    interval: 1
    running: true
    onTriggered: {
      var c = Qt.createComponent(@URL@, Component.PreferSynchronous)
      console.log("KINETIC_CHECK " + (c.status === Component.Ready ? "ready" : "error " + c.errorString().replace(/\\n/g, " ")))
      Qt.quit()
    }
  }
}
'''


def compile_error(bar_qml):
    """None if the Omarchy shell compiles this Bar.qml (or cannot be asked: no quickshell, no
    Wayland session), else its error. A scratch Quickshell, with Omarchy's shell folder linked in
    for qs.Commons and qs.Ui, compiles the file and creates nothing from it: no window, nothing on
    screen. Catches what parsing does not: an unknown type or property, a property set twice.
    (The scratch config with the shell folder linked in is how `omarchy agent look plugin` loads one.)"""
    exe = shutil.which("quickshell") or shutil.which("qs")
    shell = os.path.join(OMARCHY, "shell")
    if not exe or not os.environ.get("WAYLAND_DISPLAY") or not os.path.isdir(shell):
        return None
    work = tempfile.mkdtemp(prefix="kinetic-bar-check.")
    try:
        config = os.path.join(work, "config")
        os.mkdir(config)
        for name in os.listdir(shell):
            if name != "shell.qml":
                os.symlink(os.path.join(shell, name), os.path.join(config, name))
        url = "file://" + urllib.parse.quote(os.path.abspath(bar_qml))
        with open(os.path.join(config, "shell.qml"), "w", encoding="utf-8") as f:
            f.write(CHECK_SHELL.replace("@URL@", json.dumps(url)))
        r = subprocess.run([exe, "-p", config, "--no-color"], capture_output=True, text=True,
                           timeout=60, stdin=subprocess.DEVNULL)
        m = re.search(r"KINETIC_CHECK (ready|error (.*))", r.stdout + r.stderr)
        if not m or m.group(1) == "ready":
            return None  # ready, or the check itself did not run: parsing already passed
        return m.group(2).strip().replace("file://" + urllib.parse.quote(os.path.dirname(os.path.abspath(bar_qml))) + "/", "")
    except (OSError, subprocess.SubprocessError):
        return None
    finally:
        shutil.rmtree(work, ignore_errors=True)


def assemble(stock, dest, text):
    """The plugin's files in dest, all but its manifest: the stock bar's folder, the patched Bar.qml, the pill's QML."""
    shutil.copytree(stock, dest, dirs_exist_ok=True)
    with open(os.path.join(dest, "Bar.qml"), "w", encoding="utf-8") as f:
        f.write(text)
    for name in os.listdir(os.path.join(HERE, "qml")):
        shutil.copy2(os.path.join(HERE, "qml", name), dest)
    write_env(dest)
    with open(os.path.join(dest, "AGENTS.md"), "w", encoding="utf-8") as f:
        f.write("# Generated\n\nThis plugin is generated by `kinetic bar build` from Omarchy's stock bar plus\n"
                "Kinetic's hooks (modules/bar in the Kinetic repo). Edits here are lost on the next build.\n")


def compiled(dest, stock_text, res):
    """res if the shell compiles the bar assembled in dest; else, if it compiles with the core alone,
    that (Bar.qml in dest rewritten); else res, failed."""
    err = compile_error(os.path.join(dest, "Bar.qml"))
    if err is None:
        return res
    optional = [f for f, note in FEATURES if note]
    if any(f not in res.missing for f in optional):
        core = patch(stock_text, features=[])
        if not core.failed:
            with open(os.path.join(dest, "Bar.qml"), "w", encoding="utf-8") as f:
                f.write(core.text)
            if compile_error(os.path.join(dest, "Bar.qml")) is None:
                core.missing = optional
                core.problems = res.problems + [
                    f"the shell does not compile the bar with {', '.join(f for f in optional if f not in res.missing)}: {err}"]
                return core
    res.failed, res.text = True, None
    res.problems.append(f"the shell does not compile the patched bar: {err}")
    return res


def write_manifest(stock, dest, stock_text, res, fp):
    with open(os.path.join(stock, "manifest.json"), encoding="utf-8") as f:
        manifest = json.load(f)
    manifest.update({
        "id": "kinetic.bar",
        "name": "Kinetic Bar",
        "author": "Kinetic",
        "description": "Omarchy's bar with Kinetic's pill background and wallpaper glass. Generated by `kinetic bar build`.",
    })
    manifest["omarchy"] = dict(manifest.get("omarchy") or {}, clonedFrom="omarchy.bar")
    manifest["kinetic"] = {
        "stockSha256": hashlib.sha256(stock_text.encode()).hexdigest(),
        "stock": fp[0],
        "sources": fp[1],
        "missing": res.missing,
    }
    with open(os.path.join(dest, "manifest.json"), "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2)
        f.write("\n")


def install(stock, out, stock_text, res, fp):
    """Assemble, compile and move into place. Returns res (reduced to the core, or failed, by the compile)."""
    parent = os.path.dirname(out.rstrip("/"))
    os.makedirs(parent, exist_ok=True)
    # hidden names: the shell's plugin watcher passes over them
    tmp = tempfile.mkdtemp(prefix=".kinetic.bar.", dir=parent)
    old = os.path.join(parent, "." + os.path.basename(out.rstrip("/")) + ".old")
    try:
        assemble(stock, tmp, res.text)
        res = compiled(tmp, stock_text, res)
        if res.failed:
            shutil.rmtree(tmp, ignore_errors=True)
            return res
        write_manifest(stock, tmp, stock_text, res, fp)
        for stale in (old, out.rstrip("/") + ".old"):  # .old: what builds before 0.1.3 left on a crash
            if os.path.lexists(stale):
                shutil.rmtree(stale)
        if os.path.lexists(out):
            os.rename(out, old)
        os.rename(tmp, out)
        if os.path.lexists(old):
            shutil.rmtree(old)
    except BaseException:
        shutil.rmtree(tmp, ignore_errors=True)
        raise
    return res


def build(stock, out, check=False):
    """Patch the stock bar and check that it parses and compiles; unless check, install it at out
    (if at least the core does) and note the result."""
    bar_qml = os.path.join(stock, "Bar.qml")
    if not os.path.isfile(bar_qml):
        res = Result()
        res.failed, res.problems = True, [f"no stock bar at {stock}"]
        return res
    with open(bar_qml, encoding="utf-8") as f:
        stock_text = f.read()
    res = patch_checked(stock_text)
    if check:
        if not res.failed:
            tmp = tempfile.mkdtemp(prefix="kinetic-bar.")
            try:
                assemble(stock, tmp, res.text)
                res = compiled(tmp, stock_text, res)
            finally:
                shutil.rmtree(tmp, ignore_errors=True)
        return res
    fp = fingerprint(stock)
    if not res.failed:
        res = install(stock, out, stock_text, res, fp)
    state = read_state()
    state.update({"status": res.status, "stock": fp[0], "sources": fp[1], "missing": res.missing,
                  "problems": res.problems, "time": int(time.time())})
    write_state(state)
    return res


def describe(res, out):
    lines = []
    if res.failed:
        lines.append("kinetic bar build: the pill does not fit this Omarchy's bar:")
        lines += [f"  {p}" for p in res.problems]
        lines.append("The previous kinetic.bar (if any) is untouched. A Kinetic update may follow this Omarchy: kinetic update check")
    else:
        notes = dict(FEATURES)
        lines.append(f"built {out}" + (f", without {', '.join(res.missing)}" if res.missing else ""))
        lines += [f"  {notes[m]}" for m in res.missing]
        lines += [f"  {p}" for p in res.problems]
    return "\n".join(lines)


def notify(urgency, body):
    try:
        subprocess.run(["notify-send", "-u", urgency, "-a", "Kinetic", "Kinetic bar", body],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=10)
    except (OSError, subprocess.SubprocessError):
        print(f"Kinetic bar: {body}", file=sys.stderr)


def maybe_notify(res, sources):
    """Once per Omarchy bar and Kinetic: a failed or partial build is worth one notification, not one per login."""
    if res.status == "ok":
        return
    state = read_state()
    key = f"{sources}:{res.status}"
    if state.get("notified") == key:
        return
    if res.failed:
        notify("critical", "This Omarchy's bar changed where the pill hooks in, so the bar keeps its previous build. "
                           "A Kinetic update may follow it (kinetic update check). Details: kinetic bar status")
    else:
        notes = dict(FEATURES)
        notify("normal", "Rebuilt for this Omarchy without " + ", ".join(res.missing) + ": "
               + "; ".join(notes[m] for m in res.missing) + ". Details: kinetic bar status")
    state["notified"] = key
    write_state(state)


def sync(stock, out, want_notify):
    """Build only when what kinetic.bar is made of changed since it was built. Returns (res or None, message)."""
    if not os.path.isfile(os.path.join(stock, "Bar.qml")):
        return None, f"no stock bar at {stock}: nothing to follow"
    fp = fingerprint(stock)
    built = built_manifest(out)
    if built and built.get("sources") == fp[1]:
        return None, "kinetic.bar is up to date"
    state = read_state()
    if state.get("sources") == fp[1] and state.get("status") == "failed":
        # the very same Omarchy bar and Kinetic were tried: trying again changes nothing
        res = Result()
        res.failed, res.problems = True, state.get("problems") or []
    else:
        res = build(stock, out)
    if want_notify:
        maybe_notify(res, fp[1])
    return res, describe(res, out)


def status(stock, out):
    fp = fingerprint(stock) if os.path.isfile(os.path.join(stock, "Bar.qml")) else (None, None)
    built = built_manifest(out)
    state = read_state()
    current = bool(built) and fp[1] is not None and built.get("sources") == fp[1]
    s = {
        "built": built is not None,
        "current": current,
        "missing": (built or {}).get("missing", []) if current else [],
        "status": None,
        "problems": [],
    }
    if built is None:
        s["status"] = "not built"
    elif current:
        s["status"] = "partial" if s["missing"] else "ok"
        s["problems"] = state.get("problems", []) if state.get("sources") == fp[1] else []
    elif state.get("sources") == fp[1] and state.get("status") == "failed":
        s["status"] = "failed"
        s["problems"] = state.get("problems", [])
    else:
        s["status"] = "stale"
    return s


def status_text(s):
    notes = dict(FEATURES)
    text = {
        "not built": "kinetic.bar is not built (kinetic bar build)",
        "ok": "kinetic.bar is built from this Omarchy's bar, whole",
        "partial": "kinetic.bar is built from this Omarchy's bar, without " + ", ".join(s["missing"]),
        "failed": "kinetic.bar is an earlier build: this Omarchy's bar does not take the pill's hooks "
                  "(a Kinetic update may follow it: kinetic update check)",
        "stale": "kinetic.bar is out of date: Omarchy's bar or Kinetic changed since it was built (kinetic bar sync)",
    }[s["status"]]
    lines = [text] + [f"  {notes[m]}" for m in s["missing"]] + [f"  {p}" for p in s["problems"]]
    return "\n".join(lines)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--stock", default=os.path.join(OMARCHY, "shell/plugins/bar"))
    ap.add_argument("--out", default=os.path.join(HOME, ".config/omarchy/plugins/kinetic.bar"))
    ap.add_argument("--check", action="store_true", help="only check that the hooks apply")
    ap.add_argument("--strict", action="store_true", help="with --check: fail on a missing feature too")
    ap.add_argument("--print", action="store_true", help="print the patched Bar.qml")
    ap.add_argument("--sync", action="store_true", help="build only if Omarchy's bar or Kinetic changed")
    ap.add_argument("--notify", action="store_true", help="with --sync: a notification when the bar cannot be built whole")
    ap.add_argument("--status", action="store_true", help="whether kinetic.bar is current and whole")
    ap.add_argument("--json", action="store_true", help="with --status: as JSON")
    ap.add_argument("--env", metavar="DIR", help="only write KineticEnv.js and schema.js into DIR (for the panel)")
    args = ap.parse_args()
    if args.env:
        write_env(args.env)
        return 0
    if args.status:
        s = status(args.stock, args.out)
        print(json.dumps(s) if args.json else status_text(s))
        return 0
    if args.check or args.print:
        res = build(args.stock, args.out, check=True)
        if args.print and res.text:
            sys.stdout.write(res.text)
        elif res.failed:
            print("kinetic bar build: the pill does not fit this Omarchy's bar:\n" + "\n".join(f"  {p}" for p in res.problems),
                  file=sys.stderr)
        else:
            print(f"the pill's hooks apply to {args.stock}/Bar.qml"
                  + (f", without {', '.join(res.missing)}" if res.missing else ", every feature"))
            for p in res.problems:
                print(f"  {p}")
        return 1 if res.failed or (args.strict and res.missing) else 0
    with locked():
        if args.sync:
            res, msg = sync(args.stock, args.out, args.notify)
        else:
            res = build(args.stock, args.out)
            msg = describe(res, args.out)
    print(msg, file=sys.stderr if res and res.failed else sys.stdout)
    return 1 if res and res.failed else 0


if __name__ == "__main__":
    sys.exit(main())
