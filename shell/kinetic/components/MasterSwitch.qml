import QtQuick
import qs.Commons
import qs.Ui

// A page's own on/off, leading it: what it switches, what on (or off) means, and the switch.
// The card fills with the accent's tint while it is on.
Rectangle {
  id: card

  property var ctx: null
  property string title: ""
  property string about: ""
  property bool checked: false
  property bool busy: false
  signal toggled()

  readonly property color fg: ctx ? ctx.fg : "white"
  readonly property color accent: ctx ? ctx.accent : "white"
  readonly property real pad: width >= Style.space(480) ? Style.space(16) : Style.space(12)

  width: parent ? parent.width : 0
  implicitHeight: Math.max(text.implicitHeight, toggle.implicitHeight) + pad * 2
  radius: Style.cornerRadius
  color: checked ? Qt.rgba(accent.r, accent.g, accent.b, 0.08) : Qt.rgba(fg.r, fg.g, fg.b, 0.035)
  border.width: 1
  border.color: checked ? Qt.rgba(accent.r, accent.g, accent.b, 0.3) : Qt.rgba(fg.r, fg.g, fg.b, 0.09)
  Behavior on color { ColorAnimation { duration: Style.duration(180); easing.type: Easing.OutCubic } }

  Column {
    id: text
    anchors.left: parent.left
    anchors.right: toggle.left
    anchors.leftMargin: card.pad
    anchors.rightMargin: Style.space(12)
    anchors.verticalCenter: parent.verticalCenter
    spacing: Style.space(3)
    Text {
      width: parent.width
      textFormat: Text.PlainText
      text: card.title
      color: card.fg
      font.family: card.ctx ? card.ctx.fontFamily : Style.font.family
      font.pixelSize: Style.font.subtitle
      font.bold: true
      elide: Text.ElideRight
    }
    Text {
      width: parent.width
      visible: card.about !== ""
      textFormat: Text.PlainText
      text: card.about
      color: card.fg
      opacity: 0.65
      font.family: card.ctx ? card.ctx.fontFamily : Style.font.family
      font.pixelSize: Style.font.bodySmall
      wrapMode: Text.Wrap
    }
  }
  ToggleSwitch {
    id: toggle
    anchors.right: parent.right
    anchors.rightMargin: card.pad
    anchors.verticalCenter: parent.verticalCenter
    checked: card.checked
    busy: card.busy
    foreground: card.fg
    onToggled: card.toggled()
  }
}
