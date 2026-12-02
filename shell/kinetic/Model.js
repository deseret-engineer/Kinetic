.pragma library

// Pure helpers for the Kinetic panel. Everything here is data in,
// data out, so it can be tested with plain node.

var MAX_DESCRIBE = 512 * 1024

function parseDescribe(text) {
  text = String(text || "")
  if (text.length === 0 || text.length > MAX_DESCRIBE) return null
  try {
    var d = JSON.parse(text)
    if (!d || typeof d !== "object" || !Array.isArray(d.config)) return null
    if (!Array.isArray(d.library)) d.library = []
    if (!Array.isArray(d.palette)) d.palette = []
    return d
  } catch (e) {
    return null
  }
}

function decimalsFor(step) {
  step = Number(step) || 0
  if (step <= 0) return 2
  var s = String(step)
  var dot = s.indexOf(".")
  return dot < 0 ? 0 : Math.min(4, s.length - dot - 1)
}

// A slider step for a parameter that may not declare one.
function stepFor(item) {
  if (item.step > 0) return item.step
  if (item.type === "int") return 1
  var range = Math.abs((item.max || 1) - (item.min || 0))
  return range > 0 ? range / 100 : 0.01
}

function formatNumber(item, v) {
  v = Number(v)
  if (!isFinite(v)) return ""
  if (item.type === "int") return String(Math.round(v))
  var text = v.toFixed(decimalsFor(stepFor(item)))
  return text.indexOf(".") >= 0 ? text.replace(/\.?0+$/, "") : text
}

function formatValue(item) {
  if (!item) return ""
  switch (item.type) {
  case "bool": return item.value === true || Number(item.value) !== 0 ? "on" : "off"
  case "choice":
    if (typeof item.value === "string") return item.value
    return (item.options && item.options[item.value] !== undefined) ? String(item.options[item.value]) : String(item.value)
  case "bits": return item.options && item.options.length ? bitsNames(item.value, item.options) : bitsLabel(item.value, item.bits)
  case "color": return String(item.value)
  case "text": return String(item.value)
  default: return formatNumber(item, item.value)
  }
}

// A setting's default in words (the reset's tooltip): "" when it has none
function formatDefault(item) {
  if (!item || item["default"] === undefined || item["default"] === null) return ""
  var d = formatValue(Object.assign({}, item, { value: item["default"] }))
  return item.type === "choice" || item.type === "bool" ? titleCase(d) : d
}

function isOn(item) { return item.value === true || item.value === "true" || Number(item.value) > 0 }

// Whether a setting differs from its default (the dot beside it, its reset, its section's
// count). Numbers by value ("0.30" is 0.3), switches by on or off; a setting written in
// a config file but equal to its default is not changed. Without a default: what the
// item says (`changed`).
function isChanged(item) {
  if (!item) return false
  var v = item.value, d = item["default"]
  if (d === undefined || d === null) return !!item.changed
  if (item.type === "bool") return isOn({ value: v }) !== isOn({ value: d })
  var a = Number(v), b = Number(d)
  if (String(v).trim() !== "" && String(d).trim() !== "" && isFinite(a) && isFinite(b)) return Math.abs(a - b) > 1e-9
  return String(v) !== String(d)
}

function hasBit(mask, n) { return ((Math.round(Number(mask) || 0) >> n) & 1) === 1 }

function toggleBit(mask, n) { return (Math.round(Number(mask) || 0) ^ (1 << n)) >>> 0 }

// Life-style digits: mask 12 with 9 bits -> "23"
function bitsLabel(mask, bits) {
  var out = ""
  for (var i = 0; i < (bits || 9); i++) if (hasBit(mask, i)) out += String(i)
  return out === "" ? "none" : out
}

// the names of the bits that are on, for a bits setting with named options ("switch, theme")
function bitsNames(mask, options) {
  var on = []
  for (var i = 0; i < options.length; i++) if (hasBit(mask, i)) on.push(String(options[i]))
  return on.length === 0 ? "none" : on.join(", ")
}

function choiceIndex(item) {
  if (typeof item.value === "string") return Math.max(0, (item.options || []).indexOf(item.value))
  return Math.round(Number(item.value) || 0)
}

function choiceOptions(item) {
  var opts = item.options || []
  var out = []
  for (var i = 0; i < opts.length; i++) out.push({ value: String(opts[i]), label: titleCase(String(opts[i])) })
  return out
}

function choiceValue(item) {
  var opts = item.options || []
  if (typeof item.value === "string") return item.value
  var i = choiceIndex(item)
  return i >= 0 && i < opts.length ? String(opts[i]) : ""
}

// an option's label: its first letter up, or all of it for an acronym (CRT, not Crt)
var ACRONYMS = { crt: 1, vhs: 1, ascii: 1, cmyk: 1, rgb: 1, hdr: 1, fps: 1, cpu: 1, gpu: 1, ui: 1, lcd: 1, led: 1, hsv: 1 }
function titleCase(s) {
  if (ACRONYMS[s.toLowerCase()]) return s.toUpperCase()
  return s.length ? s.charAt(0).toUpperCase() + s.slice(1) : s
}

// A wallpaper setting's `when` against the others' values: conditions joined by "&", each
// "name=a|b", "name!=a|b", "name" (on: a choice past its first option, or not zero) or
// "!name" (off). A condition naming no setting, or one that does not parse, holds. The
// engine reads the same syntax for passes (wallpaper.c when_holds).
function paramShown(item, params) {
  var w = String(item && item.when || "").trim()
  if (w === "") return true
  return w.split("&").every(function(part) { return whenOne(part.trim(), params) })
}
function whenOne(w, params) {
  if (w === "") return true
  var m = w.match(/^(!?)\s*([A-Za-z_][A-Za-z0-9_]*)\s*(?:(!=|=)(.*))?$/)
  if (!m) return true
  var p = null
  for (var i = 0; i < (params || []).length; i++) if (params[i].name === m[2]) { p = params[i]; break }
  if (!p) return true
  if (!m[3]) {
    var on = p.type === "choice" ? choiceIndex(p) > 0 : Number(p.value) !== 0
    return m[1] ? !on : on
  }
  // choices by option name; numbers as numbers, an alternative counting only if all of it is
  // one (the engine's when_holds does the same)
  var alts = m[4].split("|").map(function(x) { return x.trim() })
  var hit = p.type === "choice"
    ? alts.indexOf(choiceValue(p)) >= 0
    : alts.some(function(x) { return x !== "" && isFinite(Number(x)) && Math.abs(Number(x) - Number(p.value)) < 1e-4 })
  return (m[3] === "=") === hit
}

// Settings by their `group`, in the order the groups first appear; settings without one first.
// Whether a setting answers a search: every word of it in its label, name, description,
// group or an option (any case)
function paramMatches(item, query) {
  var words = String(query || "").toLowerCase().split(/\s+/).filter(function(w) { return w !== "" })
  if (!item || words.length === 0) return true
  var hay = [item.label, item.name, item.description, item.group].concat(item.options || [])
    .map(function(x) { return String(x === undefined || x === null ? "" : x) }).join(" ").toLowerCase()
  return words.every(function(w) { return hay.indexOf(w) >= 0 })
}

// A setting's `when` in words, with the other settings' labels, for one it hides: words holds
// the phrases ({on: "%1 is on", off: "%1 is off", is: "%1 is %2", not: "%1 is not %2", or: " or ",
// and: ", "}). "" when it has none.
function whenText(item, params, words) {
  var w = String(item && item.when || "").trim()
  if (w === "") return ""
  var out = []
  w.split("&").forEach(function(part) {
    var m = part.trim().match(/^(!?)\s*([A-Za-z_][A-Za-z0-9_]*)\s*(?:(!=|=)(.*))?$/)
    if (!m) return
    var p = null
    for (var i = 0; i < (params || []).length; i++) if (params[i].name === m[2]) { p = params[i]; break }
    if (!p) return
    var label = String(p.label || p.name)
    if (!m[3]) { out.push((m[1] ? words.off : words.on).replace("%1", label)); return }
    var vals = m[4].split("|").map(function(v) { return titleCase(v.trim()) }).join(words.or)
    out.push((m[3] === "!=" ? words.not : words.is).replace("%1", label).replace("%2", vals))
  })
  return out.join(words.and)
}

// Which of a wallpaper's sections are open: those remembered (a list of names, those still
// among its sections), or, for a wallpaper never opened, its first
function openSections(stored, sections) {
  if (!Array.isArray(stored)) return sections.length > 0 ? [sections[0]] : []
  return stored.filter(function(s) { return sections.indexOf(s) >= 0 })
}
// a list of open sections with one opened or closed (a new list; the others keep their order)
function setOpen(list, name, open) {
  var out = (list || []).filter(function(s) { return s !== name })
  if (open) out.push(name)
  return out
}

// A wallpaper's own engine settings, as rows of its Performance section: its frame rate, its
// rate while something moves (when the engine knows it), its resolution. tr: the app's strings.
function wallPerfItems(wp, tr) {
  if (!wp) return []
  var items = [{ name: "@fps", type: "int", label: tr("fps"), min: 0, max: 240, step: 1, value: wp.fps, default: wp.fps_default,
                 description: wp.fps <= 0 ? tr("fpsStatic") : tr("fpsCap") }]
  if (wp.fps_active !== undefined)
    items.push({ name: "@fps_active", type: "int", label: tr("fpsActive"), min: 0, max: 240, step: 1, value: wp.fps_active,
                 default: wp.fps_active_default, description: wp.fps_active > wp.fps ? tr("fpsActiveHint") : tr("fpsActiveOff") })
  items.push({ name: "@scale", type: "float", label: tr("scale"), min: 0.1, max: 1, step: 0.05, value: wp.scale, default: wp.scale_default })
  return items
}

function paramGroups(params) {
  var order = [], by = {}
  for (var i = 0; i < (params || []).length; i++) {
    var g = String(params[i].group || "")
    if (!(g in by)) { by[g] = []; order.push(g) }
    by[g].push(params[i])
  }
  var first = order.indexOf("")
  if (first > 0) { order.splice(first, 1); order.unshift("") }        // the ungrouped first, the rest as they came
  return order.map(function(g) { return { group: g, items: by[g] } })
}

function groupConfig(config) {
  var groups = []
  var index = {}
  for (var i = 0; i < (config || []).length; i++) {
    var c = config[i]
    if (!(c.group in index)) {
      index[c.group] = groups.length
      groups.push({ group: c.group, items: [] })
    }
    groups[index[c.group]].items.push(c)
  }
  return groups
}

var HEX = /^#?[0-9a-fA-F]{6}$/
function normalizeHex(text) {
  text = String(text || "").trim()
  if (!HEX.test(text)) return ""
  return (text.charAt(0) === "#" ? text : "#" + text).toLowerCase()
}

// Names that reach the command line must look like identifiers or presets.
var SAFE = /^[A-Za-z0-9@#._&' -]{1,64}$/
function safeArg(s) { return SAFE.test(String(s)) }

// A path for a setting that names a file (an image): absolute or from home (~/), no control
// characters, no "..", at most 127 bytes (what the engine keeps)
var PATH = /^(\/|~\/)[^\u0000-\u001f\u007f]+$/
function safePath(s) {
  s = String(s)
  if (!PATH.test(s) || s.indexOf("/../") >= 0 || /\/\.\.$/.test(s)) return false
  try { return unescape(encodeURIComponent(s)).length <= 127 } catch (e) { return false }
}
// a dropped or chosen file's URL as a path ("file:///a%20b.png" -> "/a b.png"); "" if not a local file
function fileUrlPath(u) {
  u = String(u || "")
  if (u.indexOf("file://") === 0) { try { return decodeURIComponent(u.slice(7).replace(/^localhost/, "")) } catch (e) { return "" } }
  return u.charAt(0) === "/" ? u : ""
}

// A number typed into a setting's value box: accepts a comma as the decimal
// point, rounds integers, clamps into the setting's range. null if it is not a number.
function parseNumberInput(item, text) {
  var s = String(text || "").trim().replace(",", ".")
  if (!/^[-+]?(\d+\.?\d*|\.\d+)$/.test(s)) return null
  var v = Number(s)
  if (!isFinite(v)) return null
  if (item && item.type === "int") v = Math.round(v)
  if (item && item.min !== undefined && v < Number(item.min)) v = Number(item.min)
  if (item && item.max !== undefined && v > Number(item.max)) v = Number(item.max)
  return v
}

// The library, narrowed to wallpapers matching every word of the query (in the
// name, id or description, ignoring case). Name matches sort first.
function filterLibrary(library, query) {
  library = library || []
  var words = String(query || "").toLowerCase().split(/\s+/).filter(function(w) { return w.length > 0 })
  if (words.length === 0) return library
  var hits = []
  for (var i = 0; i < library.length; i++) {
    var w = library[i]
    var name = String(w.name || "").toLowerCase(), id = String(w.id || "").toLowerCase()
    var hay = name + " " + id + " " + String(w.description || "").toLowerCase()
    var ok = true, inName = true
    for (var k = 0; k < words.length && ok; k++) {
      ok = hay.indexOf(words[k]) >= 0
      inName = inName && (name.indexOf(words[k]) >= 0 || id.indexOf(words[k]) >= 0)
    }
    if (ok) hits.push({ w: w, rank: inName ? 0 : 1, i: i })
  }
  hits.sort(function(a, b) { return a.rank - b.rank || a.i - b.i })
  return hits.map(function(h) { return h.w })
}

function stateLabel(w) {
  if (!w) return "not running"
  var parts = [w.state === "running" ? "running" : "paused (" + w.state + ")"]
  if (w.state === "running" && w.gpu_ms > 0) parts.push(w.gpu_ms.toFixed(2) + " ms GPU")
  parts.push((w.fps > 0 ? Math.round(w.fps) + " fps" : "on change"))
  return parts.join(" · ")
}

// shell.json, as far as the Bar tab cares.
var MAX_SHELL = 1024 * 1024
function parseShell(text) {
  text = String(text || "")
  if (text.length === 0 || text.length > MAX_SHELL) return null
  try {
    var c = JSON.parse(text)
    var bar = c && typeof c.bar === "object" && c.bar ? c.bar : {}
    return {
      id: String(bar.id || "omarchy.bar"),
      background: String(bar.background || (bar.transparent === true ? "none" : "opaque")),
      pill: bar.pill && typeof bar.pill === "object" && !Array.isArray(bar.pill) ? bar.pill : {}
    }
  } catch (e) {
    return null
  }
}

// `kinetic preset list --json`
function parsePresets(text) {
  text = String(text || "")
  if (text.length === 0 || text.length > MAX_DESCRIBE) return []
  try {
    var l = JSON.parse(text)
    if (!Array.isArray(l)) return []
    return l.filter(function(x) { return x && typeof x.id === "string" && /^[a-z0-9][a-z0-9-]{0,47}$/.test(x.id) })
            .slice(0, 200)
  } catch (e) {
    return []
  }
}

// What a typed preset name becomes as an id: "My Preset!" -> "my-preset"
function presetId(name) {
  return String(name || "").toLowerCase().replace(/[^a-z0-9]+/g, "-").replace(/^-+|-+$/g, "").slice(0, 48)
}

// ~/.config/kinetic/motion.json as the Motion tab needs it.
function parseMotion(text) {
  text = String(text || "")
  try {
    var c = text.length > 0 && text.length < MAX_SHELL ? JSON.parse(text) : null
    if (!c || typeof c !== "object") return { enabled: false, options: {} }
    var o = c.options && typeof c.options === "object" && !Array.isArray(c.options) ? c.options : {}
    return { enabled: c.enabled !== false, options: o }
  } catch (e) {
    return { enabled: false, options: {} }
  }
}

// A local file's path from its file:// URL (Qt.resolvedUrl gives URLs), without a trailing slash.
function localPath(url) {
  var s = String(url || "")
  if (s.indexOf("file://") === 0) s = s.slice(7)
  try { s = decodeURIComponent(s) } catch (e) {}
  return s.length > 1 ? s.replace(/\/+$/, "") : s
}

// An option schema (modules/bar/schema.json, modules/motion/schema.json), read from the
// plugin's own files. Anything but a whole one is an empty schema: no options, no presets.
function emptySchema() { return { version: 1, groups: [], options: [], presets: {} } }

function parseSchema(text) {
  text = String(text || "")
  try {
    var s = text.length > 0 && text.length < MAX_SHELL ? JSON.parse(text) : null
    if (!s || typeof s !== "object" || !Array.isArray(s.options)) return emptySchema()
    if (!Array.isArray(s.groups)) s.groups = []
    if (!s.presets || typeof s.presets !== "object" || Array.isArray(s.presets)) s.presets = {}
    delete s["//"]
    return s
  } catch (e) {
    return emptySchema()
  }
}

// `kinetic setup status --json`: whether Kinetic is set up from this plugin's files.
// Anything unreadable counts as not known yet ({}), which the app treats as set up.
var SETUP_STATES = ["ready", "needed", "outdated", "running", "failed"]
function parseSetup(text) {
  text = String(text || "")
  try {
    var s = text.length > 0 && text.length < MAX_SHELL ? JSON.parse(text) : null
    if (!s || typeof s !== "object" || SETUP_STATES.indexOf(s.state) < 0) return {}
    return {
      state: s.state, installed: s.installed === true,
      version: typeof s.version === "string" ? s.version : "",
      installedVersion: typeof s.installedVersion === "string" ? s.installedVersion : "",
      previous: typeof s.previous === "string" ? s.previous : "",
      step: typeof s.step === "string" ? s.step : "",
      error: typeof s.error === "string" ? s.error : "",
      log: typeof s.log === "string" ? s.log : ""
    }
  } catch (e) {
    return {}
  }
}

// The command queue with one more command. A newer value for a setting that is still
// waiting (`set`, `param` or `config` with its key) takes the older one's place, so a
// slider drag never piles up stale values. Returns a new array.
function enqueue(queue, module, command, args) {
  var q = (queue || []).slice()
  var setting = args.length === 3 && ["set", "param", "config"].indexOf(args[0]) >= 0
    ? module + "\u0000" + args[0] + "\u0000" + args[1] : ""
  var item = { module: module, command: command, setting: setting }
  for (var i = 0; setting !== "" && i < q.length; i++)
    if (q[i].setting === setting) { q[i] = item; return q }
  q.push(item)
  return q
}

// A bar option row whose value is its special word ("full" radius).
function isSpecial(item) { return !!item && item.special !== undefined && item.value === item.special }

if (typeof module !== "undefined") module.exports = {
  parseShell: parseShell, parsePresets: parsePresets, parseMotion: parseMotion, presetId: presetId, isSpecial: isSpecial,
  parseDescribe: parseDescribe, decimalsFor: decimalsFor, stepFor: stepFor, formatValue: formatValue,
  formatNumber: formatNumber, formatDefault: formatDefault, isOn: isOn, isChanged: isChanged, hasBit: hasBit, toggleBit: toggleBit,
  bitsLabel: bitsLabel, bitsNames: bitsNames, choiceIndex: choiceIndex, choiceOptions: choiceOptions, choiceValue: choiceValue,
  groupConfig: groupConfig, normalizeHex: normalizeHex, safeArg: safeArg, safePath: safePath, fileUrlPath: fileUrlPath, stateLabel: stateLabel,
  filterLibrary: filterLibrary, parseNumberInput: parseNumberInput, enqueue: enqueue,
  localPath: localPath, emptySchema: emptySchema, parseSchema: parseSchema, parseSetup: parseSetup,
  paramShown: paramShown, paramGroups: paramGroups, titleCase: titleCase, paramMatches: paramMatches, whenText: whenText,
  wallPerfItems: wallPerfItems, openSections: openSections, setOpen: setOpen
}
