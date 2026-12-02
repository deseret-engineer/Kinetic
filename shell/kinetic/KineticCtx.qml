import QtQuick
import Quickshell
import Quickshell.Io
import qs.Commons
import qs.Commons as Commons
import "Model.js" as Model
import "../../lib/schema.js" as Schema

// What every Kinetic page works with (`ctx`): the data, read from the CLIs and
// the config files as they change, and the commands, which all go through the
// CLIs, so the pages, the command line and the files never disagree. The bar
// widget (Panel.qml) and the app window (App.qml) each hold one.
Item {
  id: root
  visible: false

  property QtObject bar: null        // the bar the widget sits on; null in the app window
  property bool active: false        // the host is showing: refresh now and keep live pages fresh
  property bool live: false          // the host shows a page with live engine numbers (fps, GPU)
  property string tab: "wallpaper"   // the page showing; pages may move it (the library, after a pick)
  property string query: ""          // the library's search text
  property string settingsQuery: ""  // the app's search of every setting (SearchPage)
  property Item searchField: null
  property Item scrollArea: null     // the host's ScrollView, which the wheel over a slider scrolls
  property Item focusItem: null      // what takes the keys back after a dialog or field
  property bool editingValue: false  // a value box or text field has the keys

  Commons.Translations { id: strings; directory: Qt.resolvedUrl("i18n") }
  function tr(key) { return strings.t(key) }

  // ---------- where things are ----------
  // Kinetic runs from its plugin's folder (two up from here), and `kinetic setup` puts the
  // engine in ~/.local/bin. Nothing here is generated, so the plugin loads straight from a
  // clone, before it is set up.
  readonly property string home: Model.localPath(Qt.resolvedUrl("../.."))
  readonly property string userHome: Quickshell.env("HOME")
  readonly property string cli: home + "/kinetic"
  readonly property string wallBin: userHome + "/.local/bin/kinetic-wall"
  readonly property string configDir: (Quickshell.env("XDG_CONFIG_HOME") || userHome + "/.config") + "/kinetic"
  readonly property string stateDir: (Quickshell.env("XDG_STATE_HOME") || userHome + "/.local/state") + "/kinetic"
  readonly property string dataDir: (Quickshell.env("XDG_DATA_HOME") || userHome + "/.local/share") + "/kinetic"

  // The bar's and motion's options, from their schemas in the plugin's own files
  property var barSchema: Model.emptySchema()
  property var motionSchema: Model.emptySchema()

  // ---------- setup ----------
  // `kinetic setup status --json`: whether what Kinetic runs outside its plugin (the engine,
  // the Hyprland plugin, the pill bar) is set up from these files. Until it answers, it
  // counts as set up, so nothing flashes.
  property var setup: ({})
  readonly property bool setUp: setup.installed !== false
  readonly property bool setupRunning: setup.state === "running" || setupRunProc.running
  readonly property bool setupFailed: setup.state === "failed" && !setupRunning
  property bool setupAgain: false
  function refreshSetup() { if (setupProc.running) setupAgain = true; else setupProc.running = true }
  // In a user unit of its own: setup outlives a reload of this plugin. --wait: this hears
  // when it ends even if setup.json did not exist to be watched yet.
  function runSetup() {
    if (setupRunning) return
    setupRunProc.running = true
    setup = Object.assign({}, setup, { state: "running", step: "" })
  }

  // ---------- data ----------
  property var info: null          // parsed `kinetic-wall describe`
  property bool offline: false
  readonly property var wp: info ? info.wallpaper : null
  readonly property var shown: info ? Model.filterLibrary(info.library, query) : []
  readonly property var palette: info ? info.palette : []
  // The engine is on screen: a live wallpaper, or Omarchy's background held for the glass.
  readonly property bool engineShowing: !!info && (info.enabled || !!info.still)

  property var shellCfg: Model.parseShell("")  // bar id, background, raw pill options
  readonly property var barRows: shellCfg ? Schema.items(shellCfg.pill, barSchema) : []
  readonly property var barGroups: Schema.groups(barRows, barSchema)
  readonly property var barPresets: Object.keys(barSchema.presets)
  readonly property var pillNow: shellCfg ? Schema.normalize(shellCfg.pill, barSchema) : ({})
  readonly property bool kineticBar: !!shellCfg && shellCfg.id === "kinetic.bar"
  readonly property bool pillOn: kineticBar && shellCfg.background === "pill"
  // Who draws the glass behind the pill right now; mirrors the bar's own rule.
  readonly property string glassNow: !pillOn || pillNow.opacity >= 1 || pillNow.glass === "none" ? "none"
    : pillNow.glass === "wallpaper" || (pillNow.glass === "auto" && engineShowing) ? "wallpaper"
    : "blur"

  // Motion: ~/.config/kinetic/motion.json ({enabled, options}), listed against its schema.
  property var motionCfg: ({ enabled: false, options: {} })
  readonly property var motionGroups: Schema.groups(Schema.items(motionCfg.options, motionSchema), motionSchema)
  readonly property var motionPresets: Object.keys(motionSchema.presets)

  property var presets: []
  property string currentPreset: ""

  // The sections of a wallpaper's settings that are open (WallPage), by wallpaper id: a list
  // of their names; kept while the shell runs, so the panel and the app open as they were
  // left. A wallpaper never opened shows its first. wallQuery: that page's own search.
  property var wallSections: ({})
  property string wallQuery: ""
  function sectionsOpen(id, sections) { return Model.openSections(wallSections[id], sections) }
  function setSectionsOpen(id, list) { var o = Object.assign({}, wallSections); o[id] = list; wallSections = o }

  // ---------- the app's own settings, and updates ----------
  property var appSettings: []          // `kinetic settings --json`: rows like a module's options
  property var update: ({})             // `kinetic update status --json`: what is installed, the last check
  property var branches: []             // the repository's branches (fetched when Settings opens)
  property bool updateChecking: updateCheckProc.running
  readonly property string updateStatus: update.status || ""
  readonly property string updateLog: stateDir + "/update.log"
  readonly property bool updateWaiting: ["available", "different", "unknown"].indexOf(updateStatus) >= 0
  function appSetting(key) {
    for (var i = 0; i < appSettings.length; i++) if (appSettings[i].key === key) return appSettings[i]
    return null
  }
  function refreshSettings() { if (settingsProc.running) settingsAgain = true; else settingsProc.running = true }
  function refreshUpdate() { if (updateStatusProc.running) updateAgain = true; else updateStatusProc.running = true }
  function refreshBranches() { if (!branchesProc.running) branchesProc.running = true }
  function checkUpdates() { if (!updateCheckProc.running && updateStatus !== "updating") updateCheckProc.running = true }
  // The install replaces this app and restarts the shell, so it runs as a user unit of its own.
  function applyUpdate() {
    if (updateStatus === "updating") return
    Quickshell.execDetached(["systemd-run", "--user", "--quiet", "--collect", "--unit=kinetic-update",
                             cli, "update", "apply", "--yes"])
  }
  // When the app opens: once a day at most, if the setting is on (read fresh from its file).
  function maybeCheckUpdates() { autoCheckProc.running = true }
  property bool settingsAgain: false
  property bool updateAgain: false

  // ---------- modules ----------
  // `kinetic modules --json`: every module (Kinetic's and the ones you added), its
  // manifest, whether it is on, what it needs. Until it has answered, everything counts as on.
  property var modules: []
  // A refresh asked for while one runs is not dropped: it runs again when that one ends,
  // so the last change always shows.
  property bool modulesAgain: false
  function refreshModules() { if (modulesProc.running) modulesAgain = true; else modulesProc.running = true }
  function moduleInfo(id) {
    for (var i = 0; i < modules.length; i++) if (modules[i].id === id) return modules[i]
    return null
  }
  function moduleActive(id) { var m = moduleInfo(id); return !m || m.active !== false }
  // The engine option groups modules own (shown on their pages, not the Engine page).
  readonly property var ownedEngineGroups: {
    var g = []
    for (var i = 0; i < modules.length; i++) if (modules[i].id !== "wall") g = g.concat(modules[i].engineGroups || [])
    return g
  }
  // Every page the modules declare, with what loads it: module by module (in the
  // modules' order), and a module's pages in their own `order`. The app shows a
  // module's first page as its row and nests the others under it.
  readonly property var pages: {
    var out = []
    for (var i = 0; i < modules.length; i++) {
      var m = modules[i], own = []
      for (var j = 0; j < (m.pages || []).length; j++) {
        var p = m.pages[j], q = String(p.qml)
        own.push({ id: p.id, module: m.id, label: p.label, about: p.about, icon: p.icon, order: p.order, at: j,
                   hero: !!p.hero, search: !!p.search, props: p.props || {}, builtin: m.builtin,
                   url: q.indexOf("builtin:") === 0 ? Qt.resolvedUrl("pages/" + q.slice(8) + ".qml") : "file://" + q })
      }
      own.sort(function(a, b) { return (a.order - b.order) || (a.at - b.at) })
      out = out.concat(own)
    }
    return out
  }

  // Through `kinetic <module> enable|disable` (the wallpaper's switch is its service).
  // `yes`: switch off what needs it too, which the page has already asked about.
  function setModule(id, on, yes) {
    if (!Model.safeArg(id)) return
    var q = queue.slice()
    q.push({ module: "modules", command: [root.cli, id, on ? "enable" : "disable"].concat(yes ? ["--yes"] : []) })
    queue = q
    pump()
  }

  // Adding and removing modules: inspect first (fetches, runs nothing), then
  // install exactly what was inspected, after the page's yes.
  property bool moduleBusy: moduleProc.running
  property var modulePlan: null      // what an inspect staged: {staging, modules, optional, warning}
  property string moduleError: ""
  property string moduleNote: ""
  property var askDisable: null      // {id, users}: switching id off would stop these too
  function safeSource(s) { s = String(s).trim(); return s.length > 0 && s.length < 600 && s.charAt(0) !== "-" && !/[\n\r\0]/.test(s) }
  function moduleRun(kind, args) {
    if (moduleProc.running) return
    moduleError = ""
    moduleNote = ""
    moduleProc.kind = kind
    moduleProc.command = [root.cli, "module"].concat(args)
    moduleProc.running = true
  }
  function inspectModule(source) {
    var s = String(source).trim()
    if (s.indexOf("file://") === 0) s = decodeURIComponent(s.slice(7))
    if (!safeSource(s)) { moduleError = tr("modules.badSource"); return }
    modulePlan = null
    moduleRun("inspect", ["inspect", "--json", s])
  }
  function installPlan() { if (modulePlan) moduleRun("install", ["install", "--staged", modulePlan.staging, "--yes"]) }
  function cancelPlan() { modulePlan = null }
  function removeModule(id) { if (Model.safeArg(id)) moduleRun("remove", ["remove", id, "--yes"]) }
  // Before switching a module off: which modules it would stop as well.
  function requestDisable(id) {
    if (!Model.safeArg(id) || planDisableProc.running) return
    planDisableProc.target = id
    planDisableProc.command = [root.cli, "module", "plan-disable", id]
    planDisableProc.running = true
  }

  // Adding wallpapers: fetched the way modules are, each compiled first, then
  // kept in ~/.config/kinetic/wallpapers (`kinetic wall add`). A wallpaper runs
  // no code, so what you paste or drop is added without a second question.
  // fromDrop: something dropped on the window that holds no wallpaper is
  // handed to the module installer instead.
  property bool wallBusy: wallAddProc.running
  property string wallError: ""
  property string wallNote: ""
  function addWallpaper(source, fromDrop) {
    var s = String(source).trim()
    if (s.indexOf("file://") === 0) s = decodeURIComponent(s.slice(7))
    if (wallAddProc.running) return
    if (!safeSource(s)) { wallError = tr("wall.badSource"); return }
    wallError = ""
    wallNote = ""
    wallAddProc.fromDrop = !!fromDrop
    wallAddProc.source = s
    wallAddProc.command = [root.cli, "wall", "add", "--json", "--yes", s]
    wallAddProc.running = true
  }

  // ---------- glass ----------
  // One look for the bar's glass and the windows': the engine stores the windows'
  // (wall.toml), the bar its own (shell.json). Kind "glass" sets both at once.
  readonly property var glassLook: ({
    window_refract: "refraction", window_frost: "frost", window_dispersion: "dispersion",
    window_curve: "curvature", window_saturation: "saturation", window_brightness: "brightness",
    window_specular: "specular", window_light: "lightAngle"
  })
  function engineOption(key) {
    var c = info ? info.config : []
    for (var i = 0; i < c.length; i++) if (c[i].key === key) return c[i]
    return null
  }
  readonly property string windowGlass: { var o = engineOption("window_glass"); return o ? String(o.value) : "off" }
  readonly property bool barGlassOn: pillOn && (pillNow.glass === "auto" || pillNow.glass === "wallpaper")
  readonly property bool glassOn: barGlassOn || windowGlass !== "off"

  // The master switch. Off: the bar goes back to Hyprland's blur, windows lose the
  // glass, and turning the wallpaper off hands the desktop back to Omarchy.
  function setGlass(on) {
    if (on) {
      if (pillOn && !barGlassOn) send("bar", ["set", "glass", "auto"])
      if (windowGlass === "off") send("wall", ["config", "window_glass", "see-through"])
      send("wall", ["config", "glass_still", "1"])
    } else {
      if (barGlassOn) send("bar", ["set", "glass", "blur"])
      if (windowGlass !== "off") send("wall", ["config", "window_glass", "off"])
      send("wall", ["config", "glass_still", "0"])
    }
  }

  readonly property color fg: bar ? bar.foreground : Commons.Color.foreground
  readonly property color accent: Commons.Color.accent
  readonly property string fontFamily: bar ? bar.fontFamily : Style.font.family

  // ---------- talking to the modules ----------
  property var queue: []
  property var pending: ({})       // slider drags: latest value per key, sent on a short timer

  property bool describeAgain: false
  property bool presetsAgain: false
  function refresh() { if (describeProc.running) describeAgain = true; else describeProc.running = true }
  function refreshPresets() { if (presetsProc.running) presetsAgain = true; else presetsProc.running = true }
  // Starts every part over (`kinetic reload`: the engine, the glass plugin, the shell with
  // the bar and this app). It outlives the shell, which it restarts, so it runs as a user unit.
  function reloadAll() {
    Quickshell.execDetached(["systemd-run", "--user", "--quiet", "--collect", "--unit=kinetic-reload", root.cli, "reload"])
  }
  function refocus() { if (focusItem) focusItem.forceActiveFocus() }

  // Scrolls the host by a wheel event that a control under the pointer caught
  // (SettingRow's sliders do, so the wheel scrolls instead of changing them).
  function scrollWheel(wheel) {
    var f = scrollArea ? scrollArea.contentItem : null
    if (!f || !f.interactive) return
    var dy = wheel.pixelDelta.y !== 0 ? wheel.pixelDelta.y : wheel.angleDelta.y / 120 * Style.space(60)
    f.contentY = Math.max(0, Math.min(Math.max(0, f.contentHeight - f.height), f.contentY - dy))
  }

  // The Kinetic app, on one of its modules.
  function openApp(module) {
    if (!Model.safeArg(module)) return
    Quickshell.execDetached([root.cli, "app", module])
  }

  // module: "wall" talks to the engine directly; the others go through kinetic.
  function send(module, args) {
    for (var i = 0; i < args.length; i++) if (!Model.safeArg(args[i])) return
    var cmd = module === "wall" ? [wallBin] : [cli, module]
    queue = Model.enqueue(queue, module, cmd.concat(args), args) // a newer value replaces a waiting one
    pump()
  }

  function pump() {
    if (cmdProc.running || queue.length === 0) return
    var q = queue.slice()
    var next = q.shift()
    queue = q
    cmdProc.module = next.module
    cmdProc.command = next.command
    cmdProc.running = true
  }

  // Each change is one or more commands: [module, args].
  function commandsFor(kind, key, value) {
    if (kind === "param") return [["wall", ["param", key, String(value)]]]
    if (kind === "config") return [["wall", ["config", key, String(value)]]]
    if (kind === "motion") return [["motion", ["set", key, String(value)]]]
    if (kind === "settings") return [["settings", ["set", key, String(value)]]]
    if (kind === "glass") { // the windows' glass, and the bar's matching option
      var c = [["wall", ["config", key, String(value)]]]
      if (glassLook[key]) c.push(["bar", ["set", glassLook[key], String(value)]])
      return c
    }
    return [["bar", ["set", key, String(value)]]]
  }

  function sendAll(cmds) { for (var i = 0; i < cmds.length; i++) send(cmds[i][0], cmds[i][1]) }

  // A wallpaper setting that names a file (an image): its path goes as it is (Model.safePath:
  // safeArg would refuse any path), the rest as any argument. False when it is not a path.
  function setPath(key, path) {
    if (!Model.safeArg(key) || !Model.safePath(path)) return false
    queue = Model.enqueue(queue, "wall", [wallBin, "param", key, path], ["param", key, path])
    pump()
    return true
  }

  function setValue(kind, key, value) {
    if (typeof value === "boolean") value = kind === "bar" || kind === "motion" || kind === "settings" ? (value ? "true" : "false") : (value ? "1" : "0")
    sendAll(commandsFor(kind, key, value))
  }

  function setLater(kind, key, value) {
    var p = Object.assign({}, pending)
    p[kind + "\u0000" + key] = commandsFor(kind, key, value)
    pending = p
    flushTimer.restart()
  }

  function flush() {
    var p = pending
    pending = ({})
    for (var k in p) sendAll(p[k])
  }

  function resetValue(kind, item) {
    if (kind === "param") send("wall", ["param", item.name, String(item["default"])])
    else if (kind === "config") send("wall", ["config", item.key, "default"])
    else if (kind === "glass") {
      send("wall", ["config", item.key, "default"])
      if (glassLook[item.key]) send("bar", ["unset", glassLook[item.key]])
    } else send(kind, ["unset", item.key])
  }

  Process {
    id: describeProc
    command: [root.wallBin, "describe"]
    stdout: StdioCollector { id: describeOut; waitForEnd: true }
    onExited: function(exitCode) {
      var d = exitCode === 0 ? Model.parseDescribe(describeOut.text) : null
      root.offline = d === null
      if (d) root.info = d
      if (root.describeAgain) { root.describeAgain = false; running = true }
    }
  }

  Process {
    id: presetsProc
    command: [root.cli, "preset", "list", "--json"]
    stdout: StdioCollector { id: presetsOut; waitForEnd: true }
    onExited: function(exitCode) {
      if (exitCode === 0) root.presets = Model.parsePresets(presetsOut.text)
      if (root.presetsAgain) { root.presetsAgain = false; running = true }
    }
  }

  Process {
    id: moduleProc
    property string kind: ""
    stdout: StdioCollector { id: moduleOut; waitForEnd: true }
    stderr: StdioCollector { id: moduleErr; waitForEnd: true }
    onExited: function(exitCode) {
      var err = String(moduleErr.text).trim().split("\n").pop().replace(/^kinetic module: /, "")
      if (exitCode !== 0) { root.moduleError = err || root.tr("modules.failed"); if (kind === "install") root.modulePlan = null }
      else if (kind === "inspect") {
        try { root.modulePlan = JSON.parse(moduleOut.text) } catch (e) { root.moduleError = root.tr("modules.failed") }
      } else {
        root.moduleNote = String(moduleOut.text).trim()
        if (kind === "install") root.modulePlan = null
      }
      root.refreshModules()
    }
  }

  Process {
    id: wallAddProc
    property bool fromDrop: false
    property string source: ""
    stdout: StdioCollector { id: wallAddOut; waitForEnd: true }
    onExited: function(exitCode) {
      var r = null
      try { r = JSON.parse(wallAddOut.text) } catch (e) {}
      if (r && r.notWallpaper && fromDrop) { root.tab = "modules"; root.inspectModule(source); return }
      if (!r || r.error) { root.wallError = r && r.error ? r.error : root.tr("wall.addFailed"); return }
      var added = r.added || [], skipped = r.skipped || []
      if (added.length) root.wallNote = root.tr("wall.added").replace("%1", added.map(function(a) { return a.name }).join(", "))
      if (skipped.length) root.wallError = skipped.map(function(k) { return k.id + ": " + String(k.why).split("\n")[0] }).join("\n")
      root.refresh()
    }
  }

  Process {
    id: planDisableProc
    property string target: ""
    stdout: StdioCollector { id: planDisableOut; waitForEnd: true }
    onExited: function(exitCode) {
      var users = String(planDisableOut.text).trim()
      if (exitCode !== 0) return
      if (users === "") root.setModule(target, false, false)
      else root.askDisable = { id: target, users: users.split("\n") }
    }
  }

  Process {
    id: modulesProc
    command: [root.cli, "modules", "--json"]
    stdout: StdioCollector { id: modulesOut; waitForEnd: true }
    onExited: function(exitCode) {
      if (exitCode === 0)
        try { var m = JSON.parse(modulesOut.text); if (Array.isArray(m)) root.modules = m } catch (e) {}
      if (root.modulesAgain) { root.modulesAgain = false; running = true }
    }
  }

  Process {
    id: cmdProc
    property string module: ""
    onExited: function(exitCode) {
      if (module === "preset") root.refreshPresets()
      if (module === "settings") { root.refreshSettings(); root.refreshUpdate() }
      if (root.queue.length > 0) root.pump()
      else {
        if (module !== "bar" && module !== "motion") root.refresh()
        modulesTimer.restart() // any change may switch a module on or off (the glass, the light...): once things settle
      }
    }
  }

  // The bar's options: shell.json, read as it changes (any writer: panel, CLI, editor).
  FileView {
    path: Quickshell.env("HOME") + "/.config/omarchy/shell.json"
    watchChanges: true
    printErrors: false
    onFileChanged: reload()
    onLoaded: { var c = Model.parseShell(text()); if (c) root.shellCfg = c }
  }

  Process {
    id: settingsProc
    command: [root.cli, "settings", "--json"]
    stdout: StdioCollector { id: settingsOut; waitForEnd: true }
    onExited: function(exitCode) {
      if (exitCode === 0) try { var s = JSON.parse(settingsOut.text); if (Array.isArray(s)) root.appSettings = s } catch (e) {}
      if (root.settingsAgain) { root.settingsAgain = false; running = true }
    }
  }

  Process {
    id: updateStatusProc
    command: [root.cli, "update", "status", "--json"]
    stdout: StdioCollector { id: updateStatusOut; waitForEnd: true }
    onExited: function(exitCode) {
      if (exitCode === 0) try { var u = JSON.parse(updateStatusOut.text); if (u && typeof u === "object") root.update = u } catch (e) {}
      if (root.updateAgain) { root.updateAgain = false; running = true }
    }
  }

  // Network: the check writes update.json, which the FileView below picks up.
  Process {
    id: updateCheckProc
    command: [root.cli, "update", "check"]
    onExited: root.refreshUpdate() // also when update.json did not exist to be watched yet
  }

  Process {
    id: branchesProc
    command: [root.cli, "update", "branches", "--json"]
    stdout: StdioCollector { id: branchesOut; waitForEnd: true }
    onExited: function(exitCode) {
      if (exitCode === 0) try { var b = JSON.parse(branchesOut.text); if (Array.isArray(b)) root.branches = b.filter(Model.safeArg) } catch (e) {}
    }
  }

  // The daily check, decided from the files themselves: the setting, and when the last check was.
  Process {
    id: autoCheckProc
    command: ["sh", "-c", "[ \"$(" + "\"$1\" settings get updateCheck)\" = true ] || exit 1; "
              + "last=$(jq -r '.checked // 0' \"$2\" 2>/dev/null || echo 0); [ $(( $(date +%s) - ${last:-0} )) -gt 86400 ]",
              "kinetic-autocheck", root.cli, root.stateDir + "/update.json"]
    onExited: function(exitCode) { if (exitCode === 0) root.checkUpdates() }
  }

  // update.json: written by every check and every step of an update, from the app or the terminal
  FileView {
    path: root.stateDir + "/update.json"
    watchChanges: true
    printErrors: false
    onFileChanged: { reload(); root.refreshUpdate() }
  }

  FileView {
    path: root.configDir + "/settings.json"
    watchChanges: true
    printErrors: false
    onFileChanged: { reload(); root.refreshSettings() }
  }

  FileView {
    path: root.configDir + "/motion.json"
    watchChanges: true
    printErrors: false
    onFileChanged: reload()
    onLoaded: root.motionCfg = Model.parseMotion(text())
    onLoadFailed: root.motionCfg = Model.parseMotion("")
  }

  FileView {
    path: root.stateDir + "/preset"
    watchChanges: true
    printErrors: false
    onFileChanged: reload()
    onLoaded: root.currentPreset = text().trim()
    onLoadFailed: root.currentPreset = ""
  }

  // The engine changed (on, off, restarted): its signal file says so.
  FileView {
    path: root.stateDir + "/signals/wall"
    watchChanges: true
    printErrors: false
    onFileChanged: { reload(); if (root.active) root.refresh() }
  }

  // the schemas: the plugin's own files (watched, so an edit or update shows at once)
  FileView {
    path: root.home + "/modules/bar/schema.json"
    watchChanges: true
    printErrors: false
    onFileChanged: reload()
    onLoaded: root.barSchema = Model.parseSchema(text())
  }
  FileView {
    path: root.home + "/modules/motion/schema.json"
    watchChanges: true
    printErrors: false
    onFileChanged: reload()
    onLoaded: root.motionSchema = Model.parseSchema(text())
  }

  Process {
    id: setupProc
    command: [root.cli, "setup", "status", "--json"]
    stdout: StdioCollector { id: setupOut; waitForEnd: true }
    onExited: function(exitCode) {
      var s = exitCode === 0 ? Model.parseSetup(setupOut.text) : {}
      if (s.state) root.setup = s
      if (root.setupAgain) { root.setupAgain = false; running = true }
    }
  }
  Process {
    id: setupRunProc
    command: ["systemd-run", "--user", "--quiet", "--collect", "--wait", "--unit=kinetic-setup",
              root.cli, "setup", "--yes", "--notify"]
    onExited: { root.refreshSetup(); root.refresh(); root.refreshModules() }
  }
  // setup.json: each step of a setup, from the app, an update or the terminal
  FileView {
    path: root.stateDir + "/setup.json"
    watchChanges: true
    printErrors: false
    onFileChanged: { reload(); root.refreshSetup() }
  }

  Timer { id: flushTimer; interval: 60; onTriggered: root.flush() }
  Timer { id: modulesTimer; interval: 300; onTriggered: root.refreshModules() }
  // fps and GPU time move on their own: read them every two seconds, only while shown
  Timer { interval: 2000; repeat: true; running: root.active && root.live; onTriggered: root.refresh() }

  onActiveChanged: if (active) {
    refreshSetup()
    refresh()
    refreshPresets()
    refreshModules()
    refreshSettings()
    refreshUpdate()
    Qt.callLater(root.refocus)
  }
  Component.onCompleted: { refresh(); refreshSetup() }
}
