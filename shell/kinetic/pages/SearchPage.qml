import QtQuick
import qs.Commons
import qs.Ui
import "../components"
import "../Model.js" as Model

// Every setting in Kinetic that answers the search (the app's sidebar), where it lives first
// (Wallpaper › Sky, Bar › Look, Motion, an engine group): the wallpaper's own, the bar's, the
// motion's and the engine's, each a row to change right here, the same as on its own page;
// a place's heading opens that page. A wallpaper setting its `when` hides is named, with what
// shows it.
Column {
  id: page
  property var ctx: null
  property string query: ctx ? ctx.settingsQuery : ""
  spacing: Style.space(12)

  // the window glass's look sets the bar's matching glass too (GlassPage: kind "glass")
  readonly property var glassLook: ["window_refract", "window_frost", "window_dispersion", "window_curve",
                                    "window_saturation", "window_brightness", "window_specular", "window_light"]
  // the page an engine group is shown on: its module's (Glass, Light ...), else the Engine's
  function pageOfGroup(group) {
    var mods = ctx ? ctx.modules : []
    for (var i = 0; i < mods.length; i++)
      if (mods[i].id !== "wall" && (mods[i].engineGroups || []).indexOf(group) >= 0) return pageOfModule(mods[i].id)
    return "engine"
  }
  function pageOfModule(module) {
    var ps = ctx ? ctx.pages : []
    for (var i = 0; i < ps.length; i++) if (ps[i].module === module) return ps[i].id
    return ""
  }
  function labelOf(id) {
    var ps = ctx ? ctx.pages : []
    for (var i = 0; i < ps.length; i++) if (ps[i].id === id) return ps[i].label
    return id
  }
  // places, in the sidebar's order: {page, place, rows: [{item, kind}]}
  readonly property var found: {
    if (!ctx || query.trim() === "") return []
    var out = [], q = query
    function add(pageId, sub, kind, items) {
      items = items.filter(function(it) { return Model.paramMatches(it, q) || Model.paramMatches({ label: sub }, q) })
      if (pageId === "" || items.length === 0) return
      var place = labelOf(pageId) + (sub ? "  ›  " + sub : ""), at = null
      for (var k = 0; k < out.length; k++) if (out[k].place === place) at = out[k]
      if (!at) out.push(at = { page: pageId, place: place, rows: [] })
      for (var r = 0; r < items.length; r++) at.rows.push({ item: items[r], kind: kind })
    }
    var wp = ctx.wp
    if (wp) {
      var groups = Model.paramGroups(wp.params)
      for (var i = 0; i < groups.length; i++) // those a `when` hides too: the card names what shows them
        add(pageOfModule("wall"), groups[i].group, "param", groups[i].items)
      add(pageOfModule("wall"), ctx.tr("performance"), "param", Model.wallPerfItems(wp, ctx.tr))
    }
    if (ctx.pillOn)
      for (var b = 0; b < ctx.barGroups.length; b++)
        add(pageOfModule("bar"), ctx.tr("bar.group." + ctx.barGroups[b].group), "bar", ctx.barGroups[b].items)
    for (var m = 0; m < ctx.motionGroups.length; m++)
      add(pageOfModule("motion"), ctx.motionGroups[m].group, "motion", ctx.motionGroups[m].items)
    var cfg = ctx.info ? Model.groupConfig(ctx.info.config) : []
    for (var c = 0; c < cfg.length; c++) {
      var where = pageOfGroup(cfg[c].group)
      add(where, cfg[c].group, "config", cfg[c].items.filter(function(it) { return page.glassLook.indexOf(it.key) < 0 }))
      add(where, cfg[c].group, "glass", cfg[c].items.filter(function(it) { return page.glassLook.indexOf(it.key) >= 0 }))
    }
    return out
  }

  component PlainText: Text {
    textFormat: Text.PlainText
    color: page.ctx.fg
    font.family: page.ctx.fontFamily
    font.pixelSize: Style.font.body
    elide: Text.ElideRight
  }

  PlainText {
    width: parent.width
    visible: page.found.length === 0
    text: page.ctx.tr("settingsNone").arg(page.query.trim())
    wrapMode: Text.Wrap
    elide: Text.ElideNone
    opacity: 0.6
  }
  Repeater {
    model: page.found
    delegate: SettingsCard {
      required property var modelData
      ctx: page.ctx
      title: modelData.place
      titleTooltip: page.ctx.tr("search.open")
      rows: modelData.rows
      params: page.ctx.wp ? page.ctx.wp.params : null
      showHidden: true
      onTitleClicked: { page.ctx.settingsQuery = ""; page.ctx.tab = modelData.page }
    }
  }
}
