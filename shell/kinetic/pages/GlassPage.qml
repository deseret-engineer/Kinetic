import QtQuick
import qs.Commons
import qs.Ui
import "../components"
import "../Model.js" as Model

// Rendered glass: the wallpaper bent behind the bar's capsules and behind windows.
// One switch for all of it, one look for both (kind "glass" sets the engine's
// window options and the bar's matching ones together), then what only the bar,
// only the windows, and the background have.
Column {
  id: page
  property var ctx: null
  spacing: Style.space(12)

  // the shared look, in this order; the engine's items carry the ranges and labels
  readonly property var lookKeys: ["window_refract", "window_frost", "window_dispersion", "window_curve",
                                   "window_saturation", "window_brightness", "window_specular", "window_light"]
  function engineItems(keys) {
    var out = []
    for (var i = 0; i < keys.length; i++) {
      var o = page.ctx ? page.ctx.engineOption(keys[i]) : null
      if (o) out.push(o)
    }
    return out
  }
  function barItems(keys) {
    var out = [], rows = page.ctx ? page.ctx.barRows : []
    for (var i = 0; i < keys.length; i++)
      for (var j = 0; j < rows.length; j++) if (rows[j].key === keys[i]) out.push(rows[j])
    return out
  }


  // ---------- on / off ----------
  MasterSwitch {
    ctx: page.ctx
    title: page.ctx.tr("glass.master")
    about: page.ctx.tr("glass.about") + (page.ctx.glassOn ? "" : "\n" + page.ctx.tr("glass.masterOff"))
    checked: page.ctx.glassOn
    onToggled: page.ctx.setGlass(!page.ctx.glassOn)
  }

  Column {
    width: parent.width
    spacing: Style.space(12)
    visible: page.ctx.glassOn

    // ---------- one look for the bar and the windows ----------
    SettingsCard {
      ctx: page.ctx
      title: page.ctx.tr("glass.look")
      about: page.ctx.tr("glass.lookAbout")
      items: page.engineItems(page.lookKeys)
      kind: "glass"
    }

    // ---------- the bar ----------
    SettingsCard {
      ctx: page.ctx
      title: page.ctx.tr("glass.bar")
      about: page.ctx.pillOn ? page.ctx.tr("bar.glass." + page.ctx.glassNow) : page.ctx.tr("glass.barOff")
      items: page.ctx.pillOn ? page.barItems(["glass", "bevel", "blurThreshold"]) : []
      kind: "bar"
      Button {
        visible: !page.ctx.pillOn
        text: page.ctx.tr("glass.toBar")
        bordered: true
        foreground: page.ctx.fg
        fontFamily: page.ctx.fontFamily
        onClicked: page.ctx.tab = "bar"
      }
    }

    // ---------- windows ----------
    SettingsCard {
      ctx: page.ctx
      title: page.ctx.tr("glass.windows")
      about: page.ctx.tr("glass.transparent")
      // the apps list matters only for see-through windows
      items: page.engineItems(page.ctx.windowGlass === "see-through"
                              ? ["window_glass", "window_glass_apps", "window_opacity", "window_clear_terminals", "window_bevel", "window_tint", "window_hypr_blur"]
                              : ["window_glass", "window_opacity", "window_clear_terminals", "window_bevel", "window_tint", "window_hypr_blur"])
               .concat(page.engineItems(["glass_tint_color"])) // the bar's glass has it too
      kind: "config"
    }

    // ---------- the background ----------
    SettingsCard {
      ctx: page.ctx
      title: page.ctx.tr("glass.background")
      items: page.engineItems(["glass_still"])
      kind: "config"
    }
  }
}
