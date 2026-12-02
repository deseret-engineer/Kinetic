import QtQuick
import qs.Commons
import qs.Ui
import "../Model.js" as Model

// A section of settings: a card with its name, how many of its settings differ from
// their defaults and a reset for all of them, then its rows, divided by fine lines.
// The rows are `items` of one `kind`, or `rows` ({item, kind}) when kinds mix. Wallpaper
// parameters whose `when` does not hold are left out; a search (`showHidden`) lists
// them by name with what shows them. Anything declared inside the card goes above
// the rows (a note, a button); `footer` goes below them, and `heading` takes the title's
// place. A `collapsible` card is a section you open and close: its header (click it, or
// Enter or Space with it focused) shows a chevron that turns; `open` says whether its rows
// show, `toggled` asks for the other.
Rectangle {
  id: card

  property var ctx: null
  property string title: ""
  property string about: ""                // a line under the title
  property var items: []
  property string kind: "param"
  property var rows: null                  // [{item, kind}], instead of items + kind
  property var params: null                // the wallpaper's parameters, for `when`
  property bool showHidden: false
  property bool resettable: true
  property string titleTooltip: ""         // set: the title is a link (titleClicked)
  signal titleClicked()
  property bool collapsible: false
  property bool open: true
  signal toggled()
  default property alias extra: extraColumn.data
  property alias footer: footerColumn.data
  property alias heading: headingSlot.data

  readonly property color fg: ctx ? ctx.fg : "white"
  readonly property real pad: width >= Style.space(480) ? Style.space(16) : Style.space(12)
  readonly property var allRows: rows !== null ? rows
    : (items || []).map(function(it) { return { item: it, kind: card.kind } })
  function shownOf(r) { return r.kind !== "param" || !params || Model.paramShown(r.item, params) }
  readonly property var listed: allRows.filter(function(r) { return card.showHidden || card.shownOf(r) })
  readonly property var changedRows: allRows.filter(function(r) { return card.shownOf(r) && Model.isChanged(r.item) })
  function resetAll() {
    var c = changedRows
    for (var i = 0; i < c.length; i++) ctx.resetValue(c[i].kind, c[i].item)
  }

  width: parent ? parent.width : 0
  implicitHeight: content.implicitHeight + pad * 2
  radius: Style.cornerRadius
  color: Qt.rgba(fg.r, fg.g, fg.b, 0.035)
  border.width: 1
  border.color: Qt.rgba(fg.r, fg.g, fg.b, 0.09)

  component PlainText: Text {
    textFormat: Text.PlainText
    color: card.fg
    font.family: card.ctx ? card.ctx.fontFamily : Style.font.family
    font.pixelSize: Style.font.body
    elide: Text.ElideRight
  }

  Column {
    id: content
    x: card.pad
    y: card.pad
    width: card.width - card.pad * 2
    spacing: 0

    // ---------- its name, what changed, the reset ----------
    Item {
      id: header
      visible: card.title !== "" || headingSlot.children.length > 0
      width: parent.width
      implicitHeight: visible ? Math.max(titleText.visible ? titleText.implicitHeight : headingSlot.childrenRect.height,
                                         tools.visible ? resetAllButton.implicitHeight : 0,
                                         card.collapsible ? Style.space(26) : 0) : 0
      // a section you open and close: all of the header but its reset toggles it
      activeFocusOnTab: card.collapsible
      Keys.onPressed: function(event) {
        if (!card.collapsible) return
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
          card.toggled()
          event.accepted = true
        }
      }
      Rectangle {
        visible: card.collapsible && (headerMouse.containsMouse || header.activeFocus)
        anchors.fill: parent
        anchors.margins: -Style.space(6)
        radius: Style.cornerRadius
        color: Qt.rgba(card.fg.r, card.fg.g, card.fg.b, headerMouse.containsMouse ? 0.05 : 0.03)
        border.width: header.activeFocus ? 1 : 0
        border.color: card.ctx ? card.ctx.accent : card.fg
      }
      MouseArea {
        id: headerMouse
        anchors.fill: parent
        anchors.margins: -Style.space(6)
        enabled: card.collapsible
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: card.toggled()
      }
      PanelToolTip {
        visible: card.collapsible && headerMouse.containsMouse && !resetAllButton.hot
        text: card.ctx ? card.ctx.tr(card.open ? "section.close" : "section.open") : ""
      }
      PlainText {
        id: chevron
        visible: card.collapsible
        anchors.left: parent.left
        anchors.verticalCenter: parent.verticalCenter
        width: visible ? Style.space(18) : 0
        horizontalAlignment: Text.AlignHCenter
        text: "󰅂"
        opacity: 0.7
        rotation: card.open ? 90 : 0
        Behavior on rotation { NumberAnimation { duration: Style.duration(card.open ? 180 : 120); easing.type: Easing.OutCubic } }
      }
      Item {
        id: headingSlot
        anchors.left: parent.left
        anchors.right: tools.visible ? tools.left : parent.right
        anchors.rightMargin: tools.visible ? Style.space(8) : 0
        anchors.top: parent.top
        height: childrenRect.height
      }
      PlainText {
        id: titleText
        visible: headingSlot.children.length === 0
        anchors.left: chevron.right
        anchors.leftMargin: card.collapsible ? Style.space(6) : 0
        anchors.right: tools.left
        anchors.rightMargin: Style.space(8)
        anchors.verticalCenter: parent.verticalCenter
        text: card.title + (card.titleTooltip !== "" ? "  󰁔" : "")
        font.pixelSize: Style.font.subtitle
        font.bold: true
        color: titleMouse.containsMouse || (card.collapsible && headerMouse.containsMouse) ? card.ctx.accent : card.fg
        MouseArea {
          id: titleMouse
          anchors.fill: parent
          enabled: card.titleTooltip !== ""
          hoverEnabled: true
          cursorShape: Qt.PointingHandCursor
          onClicked: card.titleClicked()
        }
        PanelToolTip { visible: titleMouse.containsMouse; text: card.titleTooltip }
      }
      Row {
        id: tools
        anchors.right: parent.right
        y: headingSlot.children.length > 0 ? 0 : (parent.height - height) / 2
        spacing: Style.space(6)
        visible: card.resettable && card.changedRows.length > 0
        PlainText {
          anchors.verticalCenter: parent.verticalCenter
          text: card.ctx ? card.ctx.tr("changedCount").replace("%1", card.changedRows.length) : ""
          opacity: 0.55
          font.pixelSize: Style.font.caption
        }
        Button {
          id: resetAllButton
          anchors.verticalCenter: parent.verticalCenter
          text: card.ctx ? card.ctx.tr("resetSection") : ""
          iconText: "󰑓"
          tooltipText: card.ctx ? card.ctx.tr("resetSection.about") : ""
          bordered: true
          foreground: card.fg
          fontFamily: card.ctx ? card.ctx.fontFamily : Style.font.family
          fontSize: Style.font.caption
          horizontalPadding: Style.space(8)
          verticalPadding: Style.space(3)
          onClicked: card.resetAll()
        }
      }
    }
    // ---------- its settings (all of what follows the header: a collapsed section hides it) ----------
    Item {
      id: body
      width: parent.width
      clip: true
      readonly property real full: bodyColumn.implicitHeight
      height: card.collapsible && !card.open ? 0 : full
      visible: height > 0
      Behavior on height {
        enabled: card.collapsible
        NumberAnimation { duration: Style.duration(card.open ? 180 : 120); easing.type: Easing.OutCubic }
      }
      Column {
        id: bodyColumn
        width: parent.width
        spacing: 0
        topPadding: card.collapsible && header.visible ? Style.space(4) : 0
        PlainText {
          width: parent.width
          visible: card.about !== ""
          topPadding: header.visible ? Style.space(4) : 0
          text: card.about
          wrapMode: Text.Wrap
          elide: Text.ElideNone
          opacity: 0.6
          font.pixelSize: Style.font.caption
        }
        Column {
          id: extraColumn
          width: parent.width
          spacing: Style.space(8)
          topPadding: children.length > 0 && (header.visible || card.about !== "") ? Style.space(10) : 0
        }

        // ---------- its settings ----------
        Repeater {
          model: card.listed
          delegate: Column {
            id: line
            required property var modelData
            required property int index
            readonly property bool shown: card.shownOf(modelData)
            readonly property bool first: index === 0 && !header.visible && card.about === "" && extraColumn.children.length === 0
            width: content.width
            spacing: 0
            Item { width: 1; height: line.first ? 0 : Style.space(10) }
            Rectangle {
              visible: !line.first
              width: parent.width
              height: 1
              color: Qt.rgba(card.fg.r, card.fg.g, card.fg.b, 0.07)
            }
            Item { width: 1; height: line.first ? 0 : Style.space(10) }
            SettingRow {
              visible: line.shown
              width: parent.width
              ctx: card.ctx
              item: line.modelData.item
              kind: line.modelData.kind
            }
            // a search found one its `when` hides: its name, and what shows it
            PlainText {
              visible: !line.shown
              width: parent.width
              wrapMode: Text.Wrap
              elide: Text.ElideNone
              opacity: 0.5
              text: visible ? (line.modelData.item.label || line.modelData.item.name) + "  ·  "
                    + card.ctx.tr("shownWhen").arg(Model.whenText(line.modelData.item, card.params || [], card.whenWords)) : ""
            }
          }
        }
        Column {
          id: footerColumn
          width: parent.width
          spacing: Style.space(8)
          topPadding: children.length > 0 ? Style.space(12) : 0
        }
      }
    }
  }

  readonly property var whenWords: ctx ? {
    on: ctx.tr("when.on"), off: ctx.tr("when.off"), is: ctx.tr("when.is"), not: ctx.tr("when.not"),
    or: ctx.tr("when.or"), and: ctx.tr("when.and")
  } : ({})
}
