import QtQuick
import QtQuick.Controls
import qs.Commons
import qs.Ui
import "../Model.js" as Model

// One row for any setting, whatever module it belongs to, picked by its type:
// a wallpaper parameter, an engine option, or a bar option. Every module
// describes its settings in the same shape, so this one row serves them all.
//
// Wide (the app): what it is on the left (its name, a dot while it differs from its
// default, what it does), its control on the right, all controls lined up in one
// column, and a reset at the far right while it is changed. Controls that need the
// width (colors, bit chips, many choices) take the line below. Narrow (the bar's
// panel): name and value on one line, the control below.
Item {
  id: row

  property var ctx: null                  // the panel: setValue, setLater, resetValue, fg, palette, tr
  property var item: ({})
  property string kind: "param"           // "param" | "config" | "bar" | "motion" | "glass" | "settings"
  readonly property string key: (kind === "param" ? item.name : item.key) || ""
  readonly property string type: item.type || "float"
  readonly property bool numeric: type === "float" || type === "int"
  readonly property bool special: Model.isSpecial(item)
  readonly property bool changed: Model.isChanged(item)
  readonly property color fg: ctx ? ctx.fg : "white"
  readonly property color accent: ctx ? ctx.accent : "white"
  readonly property string fontFamily: ctx ? ctx.fontFamily : Style.font.family
  // what the slider shows between letting go and the daemon confirming
  property bool held: false
  property real heldValue: 0
  onItemChanged: held = false
  // click a slider's number to type one: Enter sets it, Esc cancels, clicking away sets it
  property bool editing: false

  // ---------- layout ----------
  readonly property bool wide: width >= Style.space(560)
  readonly property real gap: Style.space(16)
  readonly property real resetRoom: wide ? Style.space(28) : 0
  readonly property real controlWidth: wide ? Math.min(Style.space(320), Math.round(width * 0.46)) : width
  readonly property real labelWidth: wide ? width - controlWidth - resetRoom - gap : width
  // a choice: its buttons when they fit where the control goes, else a list (wide: the
  // buttons on the line below when they fit there)
  readonly property bool isChoice: type === "choice"
  readonly property bool isFile: type === "text" && !!item.file  // a path to a file (an image): typed, chosen or dropped
  readonly property string choiceAs: !isChoice ? ""
    : choiceButtons.implicitWidth <= controlWidth ? "side"
    : wide && choiceButtons.implicitWidth <= width && (item.options || []).length <= 7 ? "below"
    : "list"
  // what sits in the control column (wide) or under the name (narrow)
  readonly property bool sideControl: numeric || type === "bool" || type === "text" || (isChoice && choiceAs !== "below")
  readonly property bool belowControl: type === "color" || type === "bits" || (isChoice && choiceAs === "below")

  implicitHeight: wide ? Math.max(labelBlock.implicitHeight, sideControl ? control.implicitHeight : 0)
                         + (belowControl ? below.implicitHeight + Style.space(8) : 0)
                       : labelBlock.implicitHeight + (control.visible ? control.implicitHeight + Style.space(6) : 0)
                         + (belowControl ? below.implicitHeight + Style.space(6) : 0)
  width: parent ? parent.width : 0

  // what the value reads: the slider's while it moves
  readonly property string valueText: special ? String(item.value)
    : numeric ? Model.formatNumber(item, slider.liveValue) : Model.formatValue(item)

  function startEdit() { editing = true }

  function finishEdit(apply, refocus, text) {
    if (!editing) return
    editing = false
    var v = apply ? Model.parseNumberInput(item, text) : null
    if (v !== null) {
      heldValue = v
      held = true
      ctx.setValue(kind, key, Model.formatNumber(item, v))
    }
    if (refocus) ctx.refocus()
  }

  component PlainText: Text {
    textFormat: Text.PlainText
    color: row.fg
    font.family: row.fontFamily
    font.pixelSize: Style.font.body
    elide: Text.ElideRight
  }

  // ---------- what it is ----------
  Column {
    id: labelBlock
    x: 0
    y: row.wide && row.sideControl ? Math.max(0, (Math.max(implicitHeight, control.implicitHeight) - implicitHeight) / 2) : 0
    width: row.labelWidth
    spacing: Style.space(3)

    Item {
      width: parent.width
      implicitHeight: Math.max(label.implicitHeight, narrowTools.implicitHeight)
      Row {
        anchors.left: parent.left
        anchors.right: narrowTools.left
        anchors.rightMargin: Style.space(8)
        anchors.verticalCenter: parent.verticalCenter
        spacing: Style.space(6)
        PlainText {
          id: label
          width: Math.min(implicitWidth, parent.width - changedDot.width - parent.spacing)
          text: row.item.label || row.key
        }
        // differs from its default
        Rectangle {
          id: changedDot
          anchors.verticalCenter: label.verticalCenter
          width: Style.space(6)
          height: width
          radius: width / 2
          color: row.accent
          visible: row.changed
        }
      }
      // narrow: the value (click to type one), the reset and a switch share the name's line
      Row {
        id: narrowTools
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        spacing: Style.space(4)
        visible: !row.wide
        Loader {
          anchors.verticalCenter: parent.verticalCenter
          active: !row.wide && row.type !== "bool" && row.type !== "color" && row.type !== "text"
          sourceComponent: valueComponent
        }
        Loader {
          anchors.verticalCenter: parent.verticalCenter
          active: !row.wide && row.changed
          sourceComponent: resetComponent
        }
        Loader {
          anchors.verticalCenter: parent.verticalCenter
          active: !row.wide && row.type === "bool"
          sourceComponent: toggleComponent
        }
      }
    }
    PlainText {
      width: parent.width
      visible: !!row.item.description
      text: row.item.description || ""
      wrapMode: Text.Wrap
      elide: Text.ElideNone
      opacity: 0.55
      font.pixelSize: Style.font.caption
    }
  }

  // ---------- its control ----------
  Item {
    id: control
    visible: row.wide ? row.sideControl : (row.sideControl && row.type !== "bool")
    x: row.wide ? row.width - row.resetRoom - row.controlWidth : 0
    y: row.wide ? Math.max(0, (Math.max(labelBlock.implicitHeight, implicitHeight) - implicitHeight) / 2) : labelBlock.implicitHeight + Style.space(6)
    width: row.controlWidth
    implicitHeight: row.numeric ? numberRow.implicitHeight
      : row.type === "bool" ? (row.wide ? wideToggle.implicitHeight : 0)
      : row.type === "text" ? textField.implicitHeight
      : row.choiceAs === "side" ? choiceButtons.implicitHeight
      : row.choiceAs === "list" ? choiceList.implicitHeight : 0

    // a number: its slider, with the value beside it (wide) to read and type
    Row {
      id: numberRow
      visible: row.numeric
      width: parent.width
      spacing: Style.space(8)

      // a special word instead of a number: radius "full"
      Button {
        id: specialChip
        visible: row.item.special !== undefined
        anchors.verticalCenter: parent.verticalCenter
        text: String(row.item.special || "")
        selected: row.special
        bordered: true
        foreground: row.fg
        fontFamily: row.fontFamily
        fontSize: Style.font.caption
        horizontalPadding: Style.space(6)
        onClicked: row.ctx.setValue(row.kind, row.key, row.item.special)
      }

      PanelSlider {
        id: slider
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width - (specialChip.visible ? specialChip.width + parent.spacing : 0)
                 - (wideValue.active ? wideValue.width + parent.spacing : 0)
        height: Style.spacing.controlHeight * 0.7
        bar: row.ctx ? row.ctx.bar : null
        // the app has no bar, where Omarchy's slider would take a fixed dark track: the theme's
        trackColor: Style.selectedFillFor(row.fg, row.accent)
        fillColor: row.fg
        knobColor: row.fg
        opacity: row.special ? 0.4 : 1
        minimum: Number(row.item.min || 0)
        maximum: Number(row.item.max === undefined ? 1 : row.item.max)
        step: Model.stepFor(row.item)
        integer: row.type === "int"
        value: row.held ? row.heldValue : (row.special ? maximum : Number(row.item.value || 0))
        onMoved: function(v) { row.heldValue = v; row.held = true; row.ctx.setLater(row.kind, row.key, Model.formatNumber(row.item, v)) }
        onReleased: function(v) { row.heldValue = v; row.held = true; row.ctx.setLater(row.kind, row.key, Model.formatNumber(row.item, v)) }
        onRightClicked: row.ctx.resetValue(row.kind, row.item)

        // Omarchy's slider turns with the mouse wheel and keeps it, so scrolling
        // the panel past a slider changed the setting. Over a slider the wheel
        // scrolls the panel; Ctrl + wheel still steps the value. Clicks and drags
        // pass through to the slider (no buttons accepted here).
        MouseArea {
          anchors.fill: parent
          acceptedButtons: Qt.NoButton
          onWheel: function(wheel) {
            wheel.accepted = true
            if (!(wheel.modifiers & Qt.ControlModifier)) {
              if (row.ctx) row.ctx.scrollWheel(wheel)
              return
            }
            if (wheel.angleDelta.y === 0 || !row.ctx) return
            var v = Number(slider.value) + (wheel.angleDelta.y > 0 ? slider.step : -slider.step)
            v = Math.max(slider.minimum, Math.min(slider.maximum, slider.integer ? Math.round(v) : v))
            row.heldValue = v
            row.held = true
            row.ctx.setLater(row.kind, row.key, Model.formatNumber(row.item, v))
          }
        }
      }
      Loader {
        id: wideValue
        anchors.verticalCenter: parent.verticalCenter
        active: row.wide && row.numeric
        width: Style.space(62)
        sourceComponent: valueComponent
      }
    }

    ToggleSwitch {
      id: wideToggle
      visible: row.wide && row.type === "bool"
      anchors.right: parent.right
      anchors.verticalCenter: parent.verticalCenter
      checked: Model.isOn(row.item)
      foreground: row.fg
      onToggled: row.ctx.setValue(row.kind, row.key, !Model.isOn(row.item))
    }

    // text: a few words (classes, tags); Enter sets them, an empty field sets "none" (a
    // wallpaper's text setting: back to its own). A file's path: typed, chosen, or dropped here.
    TextField {
      id: textField
      width: parent.width - (chooseButton.visible ? chooseButton.width + Style.space(8) : 0)
      visible: row.type === "text"
      text: row.type === "text" && String(row.item.value) !== "none" ? String(row.item.value || "") : ""
      placeholderText: row.isFile ? row.ctx.tr("imagePath") : row.type === "text" ? String(row.item["default"] || "") : ""
      maximumLength: row.isFile ? 127 : 64
      foreground: row.fg
      font.pixelSize: Style.font.bodySmall
      onActiveFocusChanged: if (row.ctx) row.ctx.editingValue = activeFocus
      onAccepted: {
        var v = text.trim()
        if (row.kind === "param" && !v.length) row.ctx.setValue(row.kind, row.key, "default")
        else if (row.isFile) row.ctx.setPath(row.key, v)
        else {
          v = v.replace(/\s+/g, " ")
          if (!v.length) v = "none"
          if (Model.safeArg(v)) row.ctx.setValue(row.kind, row.key, v)
        }
        row.ctx.refocus()
      }
    }
    Button {
      id: chooseButton
      x: parent.width - width
      anchors.verticalCenter: textField.verticalCenter
      visible: row.isFile && picker.status === Loader.Ready
      text: row.ctx ? row.ctx.tr("choose") : ""
      bordered: true
      foreground: row.fg
      fontFamily: row.fontFamily
      fontSize: Style.font.bodySmall
      onClicked: picker.item.open()
    }
    Loader {
      id: picker
      active: row.isFile
      source: "ImagePicker.qml"
      onLoaded: item.title = row.ctx ? row.ctx.tr("chooseImage") : ""
    }
    Connections {
      target: picker.item
      ignoreUnknownSignals: true
      function onAccepted() { row.ctx.setPath(row.key, Model.fileUrlPath(picker.item.selectedFile)) }
    }
    // an image dropped on the field
    DropArea {
      anchors.fill: textField
      enabled: row.isFile
      onEntered: function(d) { if (d.hasUrls) d.accept(Qt.CopyAction) }
      onDropped: function(d) {
        var p = d.hasUrls && d.urls.length ? Model.fileUrlPath(d.urls[0]) : ""
        if (p !== "" && row.ctx.setPath(row.key, p)) d.accept(Qt.CopyAction)
      }
    }

    // a few choices: their buttons, at the right (wide) where they fit; else below, or a list
    ButtonGroup {
      id: choiceButtons
      x: row.wide ? parent.width - width : 0
      visible: row.isChoice && row.choiceAs === "side"
      options: row.isChoice ? Model.choiceOptions(row.item) : []
      value: Model.choiceValue(row.item)
      foreground: row.fg
      fontFamily: row.fontFamily
      fontSize: Style.font.bodySmall
      onChanged: function(v) { row.ctx.setValue(row.kind, row.key, v) }
    }

    Dropdown {
      id: choiceList
      width: parent.width
      visible: row.isChoice && row.choiceAs === "list"
      showLabel: false
      options: row.isChoice ? Model.choiceOptions(row.item) : []
      value: Model.choiceValue(row.item)
      foreground: row.fg
      fontFamily: row.fontFamily
      onChanged: function(v) { row.ctx.setValue(row.kind, row.key, v) }
    }
  }

  // ---------- wide: the reset, at the far right while it is changed ----------
  Loader {
    id: wideReset
    active: row.wide && row.changed
    anchors.right: parent.right
    y: Math.max(0, (Math.max(labelBlock.implicitHeight, row.sideControl ? control.implicitHeight : 0) - (wideReset.item ? wideReset.item.height : 0)) / 2)
    sourceComponent: resetComponent
  }

  // ---------- controls that need the width: on the line below ----------
  Column {
    id: below
    visible: row.belowControl
    x: 0
    y: (row.wide ? Math.max(labelBlock.implicitHeight, row.sideControl ? control.implicitHeight : 0)
                 : labelBlock.implicitHeight + (control.visible ? control.implicitHeight + Style.space(6) : 0))
       + Style.space(row.wide ? 8 : 6)
    width: row.width - row.resetRoom
    spacing: Style.space(4)

    ButtonGroup {
      visible: row.isChoice && row.choiceAs === "below"
      options: visible ? Model.choiceOptions(row.item) : []
      value: Model.choiceValue(row.item)
      foreground: row.fg
      fontFamily: row.fontFamily
      fontSize: Style.font.bodySmall
      onChanged: function(v) { row.ctx.setValue(row.kind, row.key, v) }
    }

    // bitmask: one chip per neighbor count, the shape of a Life rule
    Flow {
      visible: row.type === "bits"
      width: parent.width
      spacing: Style.space(3)
      Repeater {
        model: row.type === "bits" ? (row.item.bits || 9) : 0
        delegate: Button {
          required property int index
          text: row.item.options && index < row.item.options.length ? Model.titleCase(String(row.item.options[index])) : String(index)
          selected: Model.hasBit(row.item.value, index)
          bordered: true
          foreground: row.fg
          fontFamily: row.fontFamily
          fontSize: Style.font.bodySmall
          horizontalPadding: Style.space(7)
          onClicked: row.ctx.setValue(row.kind, row.key, String(Model.toggleBit(row.item.value, index)))
        }
      }
    }

    // color: named choices (theme, accent), the theme's palette as swatches, free hex entry
    Flow {
      visible: row.type === "color"
      width: parent.width
      spacing: Style.space(4)
      Repeater {
        model: row.type === "color" ? (row.item.options || []) : []
        delegate: Button {
          required property var modelData
          text: Model.titleCase(String(modelData))
          selected: String(row.item.value) === String(modelData)
          bordered: true
          foreground: row.fg
          fontFamily: row.fontFamily
          fontSize: Style.font.caption
          horizontalPadding: Style.space(6)
          onClicked: row.ctx.setValue(row.kind, row.key, modelData)
        }
      }
      Repeater {
        model: row.type === "color" && row.ctx ? row.ctx.palette : []
        delegate: Item {
          id: swatch
          required property var modelData
          readonly property bool picked: String(row.item.value).toLowerCase() === String(modelData).toLowerCase()
          width: Style.space(22)
          height: hexField.height
          Rectangle {
            anchors.centerIn: parent
            width: Style.space(18)
            height: width
            radius: Style.cornerRadius > 0 ? width / 2 : 0
            color: swatch.modelData
            border.width: swatch.picked ? 2 : 1
            border.color: swatch.picked ? row.fg : Qt.rgba(row.fg.r, row.fg.g, row.fg.b, swatchMouse.containsMouse ? 0.6 : 0.25)
          }
          MouseArea {
            id: swatchMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: row.ctx.setValue(row.kind, row.key, swatch.modelData)
          }
        }
      }
      Row {
        spacing: Style.space(6)
        Rectangle {
          anchors.verticalCenter: parent.verticalCenter
          width: Style.space(22)
          height: Style.space(22)
          radius: Style.cornerRadius > 0 ? Style.space(4) : 0
          color: Model.normalizeHex(row.item.value) || "transparent"
          border.width: 1
          border.color: Qt.rgba(row.fg.r, row.fg.g, row.fg.b, 0.3)
        }
        TextField {
          id: hexField
          width: Style.space(100)
          text: String(row.item.value || "").charAt(0) === "#" ? String(row.item.value) : ""
          placeholderText: row.ctx ? row.ctx.tr("hexPlaceholder") : ""
          maximumLength: 7
          foreground: row.fg
          font.pixelSize: Style.font.bodySmall
          onActiveFocusChanged: if (row.ctx) row.ctx.editingValue = activeFocus
          onAccepted: {
            var hex = Model.normalizeHex(text)
            if (hex) row.ctx.setValue(row.kind, row.key, hex)
          }
        }
      }
    }
  }

  // ---------- pieces used in both layouts ----------
  // The value: a number to click and type over (Enter sets it); a word for the rest
  Component {
    id: valueComponent
    Item {
      implicitWidth: row.wide ? Style.space(62) : (row.editing ? editField.width : valueLabel.implicitWidth)
      implicitHeight: row.wide ? Style.space(26) : valueLabel.implicitHeight
      width: implicitWidth
      height: implicitHeight
      Rectangle {
        anchors.fill: parent
        visible: row.wide && row.numeric && !row.editing
        radius: Style.cornerRadius > 0 ? Style.space(4) : 0
        color: valueMouse.containsMouse ? Qt.rgba(row.fg.r, row.fg.g, row.fg.b, 0.08) : "transparent"
        border.width: 1
        border.color: Qt.rgba(row.fg.r, row.fg.g, row.fg.b, valueMouse.containsMouse ? 0.35 : 0.14)
      }
      PlainText {
        id: valueLabel
        anchors.verticalCenter: parent.verticalCenter
        anchors.right: parent.right
        anchors.rightMargin: row.wide ? Style.space(8) : 0
        width: Math.min(implicitWidth, parent.width - (row.wide ? Style.space(12) : 0))
        visible: !row.editing
        horizontalAlignment: Text.AlignRight
        text: row.valueText
        opacity: valueMouse.containsMouse ? 1 : 0.7
        font.pixelSize: Style.font.bodySmall
      }
      MouseArea {
        id: valueMouse
        anchors.fill: parent
        anchors.margins: -Style.space(3)
        enabled: row.numeric
        hoverEnabled: true
        cursorShape: Qt.IBeamCursor
        onClicked: row.startEdit()
      }
      PanelToolTip {
        visible: valueMouse.containsMouse && row.numeric && !row.editing
        text: row.ctx ? row.ctx.tr("typeValue") : ""
      }
      TextField {
        id: editField
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: row.wide ? parent.width : Style.space(76)
        visible: row.editing
        foreground: row.fg
        horizontalAlignment: TextInput.AlignRight
        verticalPadding: Style.space(1)
        horizontalPadding: Style.space(5)
        font.pixelSize: Style.font.bodySmall
        inputMethodHints: Qt.ImhFormattedNumbersOnly
        validator: RegularExpressionValidator { regularExpression: /[-+]?[0-9]*[.,]?[0-9]*/ }
        onVisibleChanged: if (visible) { text = row.valueText; forceActiveFocus(); selectAll() }
        onActiveFocusChanged: {
          if (row.ctx) row.ctx.editingValue = activeFocus
          if (!activeFocus) row.finishEdit(true, false, text)
        }
        onAccepted: row.finishEdit(true, true, text)
        Keys.onEscapePressed: function(event) { row.finishEdit(false, true, text); event.accepted = true }
      }
    }
  }

  Component {
    id: resetComponent
    PanelActionButton {
      iconText: "󰑓"
      fontSize: Style.font.body
      foreground: row.fg
      fontFamily: row.fontFamily
      tooltipText: !row.ctx ? "" : Model.formatDefault(row.item) === "" ? row.ctx.tr("reset")
        : row.ctx.tr("resetTo").replace("%1", Model.formatDefault(row.item))
      onClicked: row.ctx.resetValue(row.kind, row.item)
    }
  }

  Component {
    id: toggleComponent
    ToggleSwitch {
      checked: Model.isOn(row.item)
      foreground: row.fg
      onToggled: row.ctx.setValue(row.kind, row.key, !Model.isOn(row.item))
    }
  }
}
