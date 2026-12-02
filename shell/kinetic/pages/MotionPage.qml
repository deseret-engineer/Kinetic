import QtQuick
import qs.Commons
import qs.Ui
import "../components"

// Motion: Hyprland's window and workspace animations, and how far the live
// wallpaper moves when you switch workspace (parallax).
Column {
  id: page
  property var ctx: null
  readonly property bool on: !!ctx && ctx.motionCfg.enabled
  spacing: Style.space(12)


  MasterSwitch {
    ctx: page.ctx
    title: page.ctx.tr("motion.master")
    about: page.on ? page.ctx.tr("motion.on") : page.ctx.tr("motion.off")
    checked: page.on
    onToggled: page.ctx.send("motion", [page.on ? "off" : "on"])
  }

  PresetsCard {
    visible: page.on
    ctx: page.ctx
    names: page.ctx.motionPresets
    titleCase: true
    resetTip: page.ctx.tr("motion.resetAll")
    onPicked: function(name) { page.ctx.send("motion", ["preset", name]) }
    onResetRequested: page.ctx.send("motion", ["reset"])
  }

  Repeater {
    model: page.on ? page.ctx.motionGroups : []
    delegate: SettingsCard {
      required property var modelData
      ctx: page.ctx
      title: page.ctx.tr("motion.group." + modelData.group)
      items: modelData.items
      kind: "motion"
    }
  }
}
