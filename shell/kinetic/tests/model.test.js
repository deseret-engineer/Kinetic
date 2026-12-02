// Run with: node tests/model.test.js
const assert = require("assert")
const fs = require("fs")
const path = require("path")
const m = require("../../../tests/load")("shell/kinetic/Model.js")

assert.strictEqual(m.parseDescribe("nope"), null)
assert.strictEqual(m.parseDescribe(""), null)
assert.ok(m.parseDescribe('{"config":[],"library":[]}'))
assert.strictEqual(m.parseDescribe("x".repeat(600 * 1024)), null)

assert.strictEqual(m.bitsLabel(12, 9), "23")
assert.strictEqual(m.bitsLabel(0, 9), "none")
assert.strictEqual(m.formatValue({ type: "bits", value: 3, bits: 4, options: ["switch", "theme", "beat", "click"] }), "switch, theme")
assert.strictEqual(m.formatValue({ type: "bits", value: 0, bits: 4, options: ["switch", "theme", "beat", "click"] }), "none")
assert.strictEqual(m.formatValue({ type: "bits", value: 12, bits: 9 }), "23")
assert.strictEqual(m.titleCase("crt"), "CRT")
assert.strictEqual(m.titleCase("cmyk"), "CMYK")
assert.strictEqual(m.titleCase("dots"), "Dots")
assert.strictEqual(m.titleCase("ascii"), "ASCII")
// changed: differs from its default, numbers by value; set but equal to the default is not
assert.ok(!m.isChanged({ type: "choice", value: "off", default: "off", changed: true }))
assert.ok(m.isChanged({ type: "choice", value: "focused", default: "off", changed: true }))
assert.ok(!m.isChanged({ type: "float", value: "0.30", default: 0.3 }))
assert.ok(m.isChanged({ type: "float", value: 0.31, default: 0.3 }))
assert.ok(!m.isChanged({ type: "bool", value: "true", default: true }) && m.isChanged({ type: "bool", value: 0, default: true }))
assert.ok(m.isChanged({ type: "choice", value: 1, default: 0 }) && !m.isChanged({ name: "@fps", value: 30, default: 30 }))
assert.ok(m.isChanged({ type: "text", value: "a", changed: true }) && !m.isChanged({ type: "text", value: "a" }))
assert.ok(!m.isChanged(null))
// the default, in words, for the reset's tooltip
assert.strictEqual(m.formatDefault({ type: "float", value: 2, default: 0.5, step: 0.05 }), "0.5")
assert.strictEqual(m.formatDefault({ type: "choice", value: "neon", default: "glass", options: ["glass", "neon"] }), "Glass")
assert.strictEqual(m.formatDefault({ type: "choice", value: 1, default: 0, options: ["accent", "theme"] }), "Accent")
assert.strictEqual(m.formatDefault({ type: "bool", value: 1, default: 0 }), "Off")
assert.strictEqual(m.formatDefault({ type: "float", value: 1 }), "")
// searching settings: every word somewhere in the label, name, description, group or options
const hour = { name: "hour", label: "Hour", group: "Sky", description: "The hour of an even day", options: [] }
assert.ok(m.paramMatches(hour, "hour") && m.paramMatches(hour, "  SKY  ") && m.paramMatches(hour, "even hour"))
assert.ok(!m.paramMatches(hour, "hour moon"))
assert.ok(m.paramMatches({ name: "effect", label: "Look", options: ["clean", "crt"] }, "crt"))
assert.ok(m.paramMatches(hour, "") && m.paramMatches(hour, "   "))
// what hides a setting, in words
const words = { on: "%1 is on", off: "%1 is off", is: "%1 is %2", not: "%1 is not %2", or: " or ", and: ", " }
const ps2 = [{ name: "live", label: "Everything live", type: "bool" }, { name: "timeMode", label: "Time of day", type: "choice" },
  { name: "effect", label: "Look", type: "choice" }]
assert.strictEqual(m.whenText({ when: "!live&timeMode=set" }, ps2, words), "Everything live is off, Time of day is Set")
assert.strictEqual(m.whenText({ when: "effect=crt|vhs" }, ps2, words), "Look is CRT or VHS")
assert.strictEqual(m.whenText({ when: "effect!=clean" }, ps2, words), "Look is not Clean")
assert.strictEqual(m.whenText({ when: "live" }, ps2, words), "Everything live is on")
assert.strictEqual(m.whenText({ when: "" }, ps2, words), "")
assert.strictEqual(m.whenText({ when: "nosuch=1" }, ps2, words), "")
assert.strictEqual(m.toggleBit(12, 6), 76)
assert.strictEqual(m.toggleBit(76, 6), 12)
assert.ok(m.hasBit(8, 3) && !m.hasBit(8, 2))

assert.strictEqual(m.formatValue({ type: "int", value: 7.6 }), "8")
assert.strictEqual(m.formatValue({ type: "float", value: 0.5, step: 0.05, min: 0, max: 1 }), "0.5")
assert.strictEqual(m.formatValue({ type: "choice", value: 1, options: ["a", "b"] }), "b")
assert.strictEqual(m.formatValue({ type: "choice", value: "throttle", options: ["play", "throttle"] }), "throttle")
assert.strictEqual(m.formatValue({ type: "bool", value: 1 }), "on")
assert.strictEqual(m.formatValue({ type: "text", value: "terminal kitty" }), "terminal kitty")
assert.strictEqual(m.formatNumber({ type: "float", step: 1 }, 10), "10")
assert.strictEqual(m.formatNumber({ type: "float", step: 0.05 }, 2.5), "2.5")
assert.strictEqual(m.formatNumber({ type: "float", step: 0.1 }, 0), "0")

assert.strictEqual(m.normalizeHex("ABCDEF"), "#abcdef")
assert.strictEqual(m.normalizeHex("#12345"), "")
assert.strictEqual(m.normalizeHex("<img src=x>"), "")

assert.ok(m.safeArg("Day & Night") && m.safeArg("@fps") && m.safeArg("life") && m.safeArg("#a1b2c3"))
assert.ok(!m.safeArg("a;rm -rf") && !m.safeArg("$(x)") && !m.safeArg(""))

const g = m.groupConfig([{ key: "a", group: "X" }, { key: "b", group: "Y" }, { key: "c", group: "X" }])
assert.deepStrictEqual(g.map(x => x.group), ["X", "Y"])
assert.deepStrictEqual(g[0].items.map(x => x.key), ["a", "c"])

// markup-shaped names stay plain data: the panel renders them as PlainText
const d = m.parseDescribe('{"config":[],"library":[{"id":"x","name":"<img src=https://e.invalid/t>"}]}')
assert.strictEqual(d.library[0].name, "<img src=https://e.invalid/t>")

const lib = [
  { id: "life", name: "Game of Life", description: "cells" },
  { id: "garden", name: "Garden", description: "plants grow and bloom" },
  { id: "sand", name: "Sandbox", description: "seeds grow on wet sand" },
]
assert.strictEqual(m.filterLibrary(lib, "").length, 3)
assert.strictEqual(m.filterLibrary(lib, "   ").length, 3)
assert.deepStrictEqual(m.filterLibrary(lib, "LIFE").map(x => x.id), ["life"])
assert.deepStrictEqual(m.filterLibrary(lib, "grow").map(x => x.id), ["garden", "sand"])
assert.deepStrictEqual(m.filterLibrary(lib, "sand").map(x => x.id), ["sand"])
assert.deepStrictEqual(m.filterLibrary(lib, "seeds wet").map(x => x.id), ["sand"])
assert.deepStrictEqual(m.filterLibrary(lib, "garden bloom").map(x => x.id), ["garden"])
assert.deepStrictEqual(m.filterLibrary(lib, "zzz"), [])
// a name match ranks above a description match
assert.deepStrictEqual(m.filterLibrary([{ id: "a", name: "Pond", description: "garden" }, lib[1]], "garden").map(x => x.id), ["garden", "a"])

const f = { type: "float", min: 0, max: 3, step: 0.05 }, n = { type: "int", min: 1, max: 8 }
assert.strictEqual(m.parseNumberInput(f, "1.25"), 1.25)
assert.strictEqual(m.parseNumberInput(f, " 0,5 "), 0.5)
assert.strictEqual(m.parseNumberInput(f, ".5"), 0.5)
assert.strictEqual(m.parseNumberInput(f, "7"), 3)
assert.strictEqual(m.parseNumberInput(f, "-1"), 0)
assert.strictEqual(m.parseNumberInput(n, "4.6"), 5)
assert.strictEqual(m.parseNumberInput(n, "0"), 1)
assert.strictEqual(m.parseNumberInput(f, "abc"), null)
assert.strictEqual(m.parseNumberInput(f, ""), null)
assert.strictEqual(m.parseNumberInput(f, "1e9"), null)
assert.strictEqual(m.parseNumberInput(f, "1.2.3"), null)
assert.strictEqual(m.parseNumberInput({ type: "float", min: -2, max: 2 }, "-1.5"), -1.5)

// shell.json for the Bar tab
assert.deepStrictEqual(m.parseShell('{"bar":{"id":"kinetic.bar","background":"pill","pill":{"style":"glass"}}}'),
  { id: "kinetic.bar", background: "pill", pill: { style: "glass" } })
assert.deepStrictEqual(m.parseShell('{"bar":{"transparent":true,"pill":[1]}}'), { id: "omarchy.bar", background: "none", pill: {} })
assert.strictEqual(m.parseShell("{oops"), null)

// presets
assert.deepStrictEqual(m.parsePresets('[{"id":"ink"},{"id":"../x"},{"id":"A"},null]').map(x => x.id), ["ink"])
assert.deepStrictEqual(m.parsePresets("nope"), [])
assert.strictEqual(m.presetId("  My Preset! 2 "), "my-preset-2")
assert.strictEqual(m.presetId("$(rm)"), "rm")
assert.strictEqual(m.presetId("!!!"), "")

assert.ok(m.isSpecial({ special: "full", value: "full" }))
assert.ok(!m.isSpecial({ special: "full", value: 12 }) && !m.isSpecial({ value: "full" }))

assert.deepStrictEqual(m.parseMotion('{"enabled":true,"options":{"parallax":0.3}}'), { enabled: true, options: { parallax: 0.3 } })
assert.deepStrictEqual(m.parseMotion('{"options":[1]}'), { enabled: true, options: {} })
assert.deepStrictEqual(m.parseMotion(""), { enabled: false, options: {} })
assert.deepStrictEqual(m.parseMotion("{bad"), { enabled: false, options: {} })

// paths from URLs, schemas and setup state read defensively
assert.strictEqual(m.localPath("file:///home/a%20b/plugins/x/"), "/home/a b/plugins/x")
assert.strictEqual(m.localPath("file:///"), "/")
assert.deepStrictEqual(m.parseSchema(""), m.emptySchema())
assert.deepStrictEqual(m.parseSchema('{"options": 3}'), m.emptySchema())
const bar = m.parseSchema(fs.readFileSync(path.join(__dirname, "../../../modules/bar/schema.json"), "utf8"))
assert.ok(bar.options.length > 10 && Object.keys(bar.presets).length > 0 && !("//" in bar))
assert.deepStrictEqual(m.parseSetup('{"state": "nope"}'), {})
assert.deepStrictEqual(m.parseSetup("{bad"), {})
const st = m.parseSetup('{"state": "needed", "installed": false, "version": "0.2.0", "step": 3, "error": null}')
assert.strictEqual(st.state, "needed"); assert.strictEqual(st.installed, false); assert.strictEqual(st.step, "")

// the command queue: a waiting value for the same setting is replaced, in place
let q = m.enqueue([], "bar", ["k", "bar", "set", "radius", "8"], ["set", "radius", "8"])
q = m.enqueue(q, "wall", ["w", "next"], ["next"])
q = m.enqueue(q, "bar", ["k", "bar", "set", "radius", "12"], ["set", "radius", "12"])
assert.deepStrictEqual(q.map(x => x.command.slice(-1)[0]), ["12", "next"])
q = m.enqueue(q, "motion", ["k", "motion", "set", "radius", "3"], ["set", "radius", "3"]) // another module's
q = m.enqueue(q, "bar", ["k", "bar", "set", "shadow", "true"], ["set", "shadow", "true"])
q = m.enqueue(q, "wall", ["w", "next"], ["next"]) // not a setting: both run
assert.strictEqual(q.length, 5)
const before = q
assert.notStrictEqual(m.enqueue(before, "bar", ["x"], ["set", "radius", "1"]), before) // a new array
assert.strictEqual(before[0].command.slice(-1)[0], "12")

// a wallpaper setting's `when`, the same syntax the engine skips passes by
{
  const ps = [{ name: "effect", type: "choice", options: ["none", "crt", "dots"], value: "dots" },
              { name: "live", type: "bool", value: 0 }, { name: "cell", type: "float", value: 8 },
              { name: "mode", type: "choice", options: ["set", "live"], value: 0 }]
  const t = w => m.paramShown({ when: w }, ps)
  assert.strictEqual(t(""), true)
  assert.strictEqual(t("effect=dots"), true)
  assert.strictEqual(t("effect=crt|dots"), true)
  assert.strictEqual(t("effect=none"), false)
  assert.strictEqual(t("effect!=none"), true)
  assert.strictEqual(t("effect!=crt|dots"), false)
  assert.strictEqual(t("effect"), true)              // a choice past its first option
  assert.strictEqual(t("mode"), false)               // a choice on its first option (by index)
  assert.strictEqual(t("!live"), true)
  assert.strictEqual(t("live"), false)
  assert.strictEqual(t("!live&effect=dots"), true)   // all must hold
  assert.strictEqual(t("!live&effect=crt"), false)
  assert.strictEqual(t("cell=8"), true)
  assert.strictEqual(t("cell!=8|9"), false)
  assert.strictEqual(t("nosuch=1"), true)            // names nothing: shown
  assert.strictEqual(t("=="), true)                  // does not parse: shown
  assert.strictEqual(t(" !live & effect = dots "), true) // spaces around anything
  assert.strictEqual(t("effect=none | dots"), true)
  assert.strictEqual(t("cell=8.0"), true)            // numbers as numbers
  assert.strictEqual(t("cell!=8.0"), false)
  assert.strictEqual(t("cell=8x"), false)            // not all a number: no match
  assert.strictEqual(t("live=on"), false)
  const g = m.paramGroups([{ name: "a", group: "One" }, { name: "b", group: "" }, { name: "c", group: "Two" }, { name: "d", group: "One" }])
  assert.deepStrictEqual(g.map(x => [x.group, x.items.map(i => i.name).join("")]), [["", "b"], ["One", "ad"], ["Two", "c"]])
}

// a wallpaper's open sections: the first for one never opened, what was kept otherwise
assert.deepStrictEqual(m.openSections(undefined, ["Mark", "Sky", "Sea"]), ["Mark"])
assert.deepStrictEqual(m.openSections(undefined, []), [])
assert.deepStrictEqual(m.openSections([], ["Mark", "Sky"]), [])
assert.deepStrictEqual(m.openSections(["Sky", "Gone", "Mark"], ["Mark", "Sky"]), ["Sky", "Mark"])
assert.deepStrictEqual(m.setOpen(["Mark"], "Sky", true), ["Mark", "Sky"])
assert.deepStrictEqual(m.setOpen(["Mark", "Sky"], "Mark", false), ["Sky"])
assert.deepStrictEqual(m.setOpen(["Mark"], "Mark", true), ["Mark"])
assert.deepStrictEqual(m.setOpen(null, "Sky", true), ["Sky"])

// an image setting's path: absolute or from home, nothing that could not be a file's
assert.ok(m.safePath("/home/me/Pictures/logo.png") && m.safePath("~/Pictures/my logo.webp") && m.safePath("/tmp/ä.png"))
assert.ok(!m.safePath("Pictures/logo.png") && !m.safePath("-rf") && !m.safePath("/a/../b.png") && !m.safePath("/a/..")
  && !m.safePath("/a\nb.png") && !m.safePath("") && !m.safePath("/" + "x".repeat(127)))
assert.strictEqual(m.fileUrlPath("file:///home/me/my%20logo.png"), "/home/me/my logo.png")
assert.strictEqual(m.fileUrlPath("file://localhost/tmp/a.png"), "/tmp/a.png")
assert.strictEqual(m.fileUrlPath("/tmp/a.png"), "/tmp/a.png")
assert.strictEqual(m.fileUrlPath("https://example.com/a.png"), "")

console.log("model tests passed")
