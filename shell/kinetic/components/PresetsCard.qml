import QtQuick
import qs.Commons
import qs.Ui

// Presets: a look in one click. A card of chips, one per preset, and (with resetTip) a
// button putting every option back to its default.
SettingsCard {
  id: card

  property var names: []           // the presets, as their commands know them
  property bool titleCase: false   // show "liquid" as "Liquid"
  property string resetTip: ""     // set: a reset button after the chips, with this tooltip
  signal picked(string name)
  signal resetRequested()

  title: ctx ? ctx.tr("presets") : ""
  resettable: false

  Flow {
    width: parent.width
    spacing: Style.space(4)
    Repeater {
      model: card.names
      delegate: Button {
        required property var modelData
        text: card.titleCase ? String(modelData).charAt(0).toUpperCase() + String(modelData).slice(1) : String(modelData)
        bordered: true
        foreground: card.fg
        fontFamily: card.ctx ? card.ctx.fontFamily : Style.font.family
        fontSize: Style.font.bodySmall
        onClicked: card.picked(String(modelData))
      }
    }
    Button {
      visible: card.resetTip !== ""
      iconText: "󰑓"
      tooltipText: card.resetTip
      bordered: true
      foreground: card.fg
      onClicked: card.resetRequested()
    }
  }
}
