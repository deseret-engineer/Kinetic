import QtQuick
import qs.Commons
import qs.Ui

// Setting Kinetic up: what `kinetic setup` does outside the plugin's folder, asked once
// before it runs, then its progress, and what to do if it stopped. After an update of the
// plugin, setup runs again by itself; this page shows only if that stopped.
Column {
  id: page
  property var ctx: null
  spacing: Style.space(10)

  Component.onCompleted: ctx.refreshSetup()

  component PlainText: Text {
    textFormat: Text.PlainText
    color: page.ctx.fg
    font.family: page.ctx.fontFamily
    font.pixelSize: Style.font.body
    elide: Text.ElideNone
    wrapMode: Text.Wrap
  }

  readonly property var s: ctx ? ctx.setup : ({})
  readonly property string phase: ctx.setupRunning ? "running" : (s.state || "")

  // ---------- not set up: what it will do, and the yes ----------
  Column {
    width: parent.width
    spacing: Style.space(8)
    visible: page.phase === "needed"
    PlainText { width: parent.width; text: page.ctx.tr("setup.intro") }
    Repeater {
      model: ["setup.build", "setup.service", "setup.places"].concat(page.s.previous ? ["setup.previous"] : [])
      delegate: PlainText {
        required property var modelData
        width: page.width
        text: "·  " + page.ctx.tr(modelData).replace("%1", page.s.previous || "")
        opacity: 0.8
      }
    }
    PlainText { width: parent.width; text: page.ctx.tr("setup.after"); opacity: 0.6; font.pixelSize: Style.font.bodySmall }
  }

  // ---------- set up before, from other files: it follows by itself ----------
  PlainText {
    width: parent.width
    visible: page.phase === "outdated"
    text: page.ctx.tr("setup.outdated")
  }

  // ---------- running ----------
  Column {
    width: parent.width
    spacing: Style.space(4)
    visible: page.phase === "running"
    PlainText { width: parent.width; text: page.ctx.tr("setup.running").replace("%1", page.s.step || "") }
    PlainText {
      width: parent.width
      text: page.ctx.tr("setup.runningAbout").replace("%1", page.s.log || "")
      opacity: 0.6
      font.pixelSize: Style.font.caption
    }
  }

  // ---------- stopped ----------
  Column {
    width: parent.width
    spacing: Style.space(4)
    visible: page.phase === "failed"
    PlainText { width: parent.width; text: page.ctx.tr("setup.failed").replace("%1", page.s.error || ""); color: page.ctx.accent }
    PlainText {
      width: parent.width
      text: page.ctx.tr("setup.log").replace("%1", page.s.log || "")
      opacity: 0.6
      font.pixelSize: Style.font.caption
    }
  }

  // ---------- done ----------
  PlainText {
    width: parent.width
    visible: page.phase === "ready"
    text: page.ctx.tr("setup.done").replace("%1", page.s.version || "")
  }

  Row {
    spacing: Style.space(8)
    Button {
      visible: page.phase === "needed" || page.phase === "failed" || page.phase === "outdated"
      text: page.ctx.tr(page.phase === "needed" ? "setup.button" : page.phase === "failed" ? "setup.retry" : "setup.now")
      bordered: true
      foreground: page.ctx.accent
      fontFamily: page.ctx.fontFamily
      onClicked: page.ctx.runSetup()
    }
    Button {
      visible: page.phase === "ready"
      text: page.ctx.tr("setup.show")
      bordered: true
      foreground: page.ctx.fg
      fontFamily: page.ctx.fontFamily
      onClicked: page.ctx.tab = "wallpaper"
    }
  }
}
