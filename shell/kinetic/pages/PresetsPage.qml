import QtQuick
import qs.Commons
import qs.Ui
import "../components"
import "../Model.js" as Model

// Presets: a wallpaper, a bar and motion, applied in one click; save the current setup as one.
Column {
  id: page
  property var ctx: null
  spacing: Style.space(12)

  component PlainText: Text {
    textFormat: Text.PlainText
    color: page.ctx.fg
    font.family: page.ctx.fontFamily
    font.pixelSize: Style.font.body
    elide: Text.ElideRight
  }

  readonly property var mine: (ctx ? ctx.presets : []).filter(function(p) { return !!p.mine })
  readonly property var bundled: (ctx ? ctx.presets : []).filter(function(p) { return !p.mine })

  // One preset: click to apply it; the one applied last is marked; yours can be removed.
  component PresetRow: Item {
    id: preset
    required property var modelData
    readonly property bool current: modelData.id === page.ctx.currentPreset
    width: parent ? parent.width : 0
    implicitHeight: text.implicitHeight + Style.space(16)

    Rectangle {
      anchors.fill: parent
      anchors.leftMargin: -Style.space(8)
      anchors.rightMargin: -Style.space(8)
      radius: Style.cornerRadius
      color: preset.current ? Style.selectionFillFor(page.ctx.fg, page.ctx.accent)
           : (presetMouse.containsMouse ? Qt.rgba(page.ctx.fg.r, page.ctx.fg.g, page.ctx.fg.b, 0.06) : "transparent")
    }
    MouseArea {
      id: presetMouse
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onClicked: page.ctx.send("preset", ["apply", preset.modelData.id])
    }
    Column {
      id: text
      anchors.left: parent.left
      anchors.right: tools.left
      anchors.rightMargin: Style.space(8)
      anchors.verticalCenter: parent.verticalCenter
      spacing: Style.space(2)
      PlainText {
        width: parent.width
        text: preset.modelData.name
        font.bold: preset.current
      }
      PlainText {
        width: parent.width
        visible: preset.modelData.description !== ""
        text: preset.modelData.description
        wrapMode: Text.Wrap
        elide: Text.ElideNone
        opacity: 0.6
        font.pixelSize: Style.font.caption
      }
      PlainText {
        width: parent.width
        text: (preset.modelData.wallpaper || page.ctx.tr("presets.noWallpaper")) + "  ·  " + String(preset.modelData.bar || "")
        opacity: 0.45
        font.pixelSize: Style.font.caption
      }
    }
    Row {
      id: tools
      anchors.right: parent.right
      anchors.verticalCenter: parent.verticalCenter
      spacing: Style.space(4)
      PlainText {
        anchors.verticalCenter: parent.verticalCenter
        visible: preset.current
        text: "󰄬  " + page.ctx.tr("presets.applied")
        color: page.ctx.accent
        font.pixelSize: Style.font.caption
      }
      PanelActionButton {
        anchors.verticalCenter: parent.verticalCenter
        visible: !!preset.modelData.mine
        iconText: "󰆴"
        fontSize: Style.font.body
        foreground: page.ctx.fg
        fontFamily: page.ctx.fontFamily
        tooltipText: page.ctx.tr("presets.remove")
        onClicked: page.ctx.send("preset", ["remove", preset.modelData.id])
      }
    }
  }

  // ---------- save what is showing ----------
  SettingsCard {
    ctx: page.ctx
    title: page.ctx.tr("presets.save")
    about: page.ctx.tr("presets.saveAbout")
    resettable: false
    Row {
      width: parent.width
      spacing: Style.space(6)
      TextField {
        id: name
        width: parent.width - saveButton.width - parent.spacing
        placeholderText: page.ctx.tr("presets.namePlaceholder")
        maximumLength: 40
        foreground: page.ctx.fg
        onActiveFocusChanged: page.ctx.editingValue = activeFocus
        onAccepted: saveButton.save()
        Keys.onEscapePressed: function(event) { page.ctx.refocus(); event.accepted = true }
      }
      Button {
        id: saveButton
        text: page.ctx.tr("presets.saveButton")
        bordered: true
        enabled: Model.presetId(name.text) !== ""
        foreground: page.ctx.fg
        fontFamily: page.ctx.fontFamily
        function save() {
          var id = Model.presetId(name.text)
          if (id === "") return
          page.ctx.send("preset", ["save", id])
          name.text = ""
          page.ctx.refocus()
        }
        onClicked: save()
      }
    }
  }

  // ---------- yours, then Kinetic's ----------
  SettingsCard {
    visible: page.mine.length > 0
    ctx: page.ctx
    title: page.ctx.tr("presets.yours")
    about: page.ctx.tr("presets.about")
    resettable: false
    Repeater { model: page.mine; delegate: PresetRow {} }
  }
  SettingsCard {
    visible: page.bundled.length > 0
    ctx: page.ctx
    title: page.ctx.tr("presets.bundled")
    about: page.mine.length === 0 ? page.ctx.tr("presets.about") : ""
    resettable: false
    Repeater { model: page.bundled; delegate: PresetRow {} }
  }
}
