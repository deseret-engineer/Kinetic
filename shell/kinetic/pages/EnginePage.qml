import QtQuick
import qs.Commons
import qs.Ui
import "../components"
import "../Model.js" as Model

// The wallpaper engine's global options, grouped.
Column {
  id: page
  property var ctx: null
  // groups other modules own and show on their own pages (Glass, Light ...)
  property var exclude: ctx ? ctx.ownedEngineGroups : []
  spacing: Style.space(12)

  Repeater {
    model: page.ctx.info ? Model.groupConfig(page.ctx.info.config).filter(function(g) { return page.exclude.indexOf(g.group) < 0 }) : []
    delegate: SettingsCard {
      required property var modelData
      ctx: page.ctx
      title: modelData.group
      items: modelData.items
      kind: "config"
    }
  }
}
