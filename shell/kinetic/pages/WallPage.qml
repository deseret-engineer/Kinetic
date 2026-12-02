import QtQuick
import qs.Commons
import qs.Ui
import "../components"
import "../Model.js" as Model

// The running wallpaper: transport, presets, and its settings. They come in sections (its
// groups, and Performance: its own frame rate and resolution), each a card you open and close
// by its header (several at once, remembered for each wallpaper), with how many of its settings
// you changed and its Reset. A search above them finds settings in every section at once (the
// app's sidebar searches all of Kinetic as well).
Column {
  id: page
  property var ctx: null
  readonly property var wp: ctx ? ctx.wp : null
  property string query: ctx ? ctx.wallQuery : ""
  readonly property bool searching: query.trim() !== ""
  spacing: Style.space(12)

  // the wallpaper's groups; the settings with none lead, above the sections
  readonly property var groups: wp ? Model.paramGroups(wp.params) : []
  readonly property var lead: groups.length > 0 && groups[0].group === "" ? groups[0].items : []
  // the engine's own settings for this wallpaper, as one more section
  readonly property string perfName: ctx ? ctx.tr("performance") : ""
  readonly property var perfItems: ctx ? Model.wallPerfItems(wp, ctx.tr) : []
  readonly property var sections: {
    var s = []
    for (var i = 0; i < groups.length; i++) if (groups[i].group !== "") s.push(groups[i].group)
    if (wp) s.push(perfName)
    return s
  }
  // the sections open (a wallpaper never opened: its first)
  readonly property var openList: ctx && wp ? ctx.sectionsOpen(wp.id, sections) : []
  readonly property bool allOpen: sections.length > 0 && openList.length === sections.length
  function toggle(name) { ctx.setSectionsOpen(wp.id, Model.setOpen(openList, name, openList.indexOf(name) < 0)) }
  function setAll(open) { ctx.setSectionsOpen(wp.id, open ? sections.slice() : []) }
  function setQuery(q) {
    if (q === query) return
    if (ctx) ctx.wallQuery = q
    else query = q
  }
  function itemsOf(name) {
    if (name === perfName) return perfItems
    for (var i = 0; i < groups.length; i++) if (groups[i].group === name) return groups[i].items
    return []
  }
  // a search: the matches of every section in turn, those that lead first
  readonly property var found: {
    if (!searching) return []
    var out = [], names = [""].concat(sections)
    for (var i = 0; i < names.length; i++) {
      var items = (names[i] === "" ? lead : itemsOf(names[i])).filter(function(p) { return Model.paramMatches(p, page.query) })
      if (items.length > 0) out.push({ group: names[i], items: items })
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
  component Tool: Button { bordered: true; foreground: page.ctx.fg }

  PlainText {
    width: parent.width
    visible: !page.wp
    text: page.ctx.tr("noWallpaper")
    wrapMode: Text.Wrap
    opacity: 0.6
  }

  PlainText {
    width: parent.width
    visible: !!page.wp
    text: page.wp ? page.wp.description : ""
    wrapMode: Text.Wrap
    elide: Text.ElideNone
    opacity: 0.7
    font.pixelSize: Style.font.bodySmall
  }

  Row {
    spacing: Style.space(4)
    Tool { iconText: "󰒮"; tooltipText: page.ctx.tr("prev"); onClicked: page.ctx.send("wall", ["prev"]) }
    Tool {
      iconText: page.ctx.info && page.ctx.info.paused ? "󰐊" : "󰏤"
      tooltipText: page.ctx.info && page.ctx.info.paused ? page.ctx.tr("resume") : page.ctx.tr("pause")
      onClicked: page.ctx.send("wall", ["toggle-pause"])
    }
    Tool { iconText: "󰒭"; tooltipText: page.ctx.tr("next"); onClicked: page.ctx.send("wall", ["next"]) }
    Tool { iconText: "󰒝"; tooltipText: page.ctx.tr("random"); onClicked: page.ctx.send("wall", ["random"]) }
    Tool { iconText: "󰑓"; tooltipText: page.ctx.tr("resetAll"); visible: !!page.wp; onClicked: page.ctx.send("wall", ["param-reset"]) }
    Tool { iconText: "󰜉"; tooltipText: page.ctx.tr("restart"); visible: !!page.wp; onClicked: page.ctx.send("wall", ["restart"]) }
  }

  PresetsCard {
    visible: !!page.wp && page.wp.presets.length > 0
    ctx: page.ctx
    names: page.wp ? page.wp.presets : []
    about: page.ctx.tr("wall.presetsAbout")
    onPicked: function(name) { page.ctx.send("wall", ["preset", name]) }
  }

  PlainText {
    visible: !!page.wp && page.wp.params.length === 0
    text: page.ctx.tr("noParams")
    opacity: 0.5
  }
  // ---------- the search, and opening or closing every section ----------
  Row {
    width: parent.width
    spacing: Style.space(8)
    visible: !!page.wp && page.wp.params.length > 0
    TextField {
      id: search
      width: parent.width - (expandAll.visible ? expandAll.width + parent.spacing : 0)
      placeholderText: page.ctx.tr("wall.search")
      foreground: page.ctx.fg
      text: page.query
      onTextChanged: page.setQuery(text)
      onActiveFocusChanged: page.ctx.editingValue = activeFocus
      Keys.onEscapePressed: function(event) {
        if (text !== "") text = ""
        else page.forceActiveFocus()
        event.accepted = true
      }
    }
    Button {
      id: expandAll
      anchors.verticalCenter: search.verticalCenter
      visible: !page.searching && page.sections.length > 1
      text: page.ctx.tr(page.allOpen ? "collapseAll" : "expandAll")
      iconText: page.allOpen ? "󰅃" : "󰅀"
      bordered: true
      foreground: page.ctx.fg
      fontFamily: page.ctx.fontFamily
      fontSize: Style.font.bodySmall
      onClicked: page.setAll(!page.allOpen)
    }
  }

  // ---------- by section ----------
  Column {
    width: parent.width
    spacing: Style.space(12)
    visible: !!page.wp && !page.searching
    // the settings that lead (a master switch: Everything live), above every section
    SettingsCard {
      visible: page.lead.length > 0
      ctx: page.ctx
      items: page.lead
      params: page.wp ? page.wp.params : null
      resettable: false
    }
    // each section a card you open and close by its header
    Repeater {
      model: page.sections
      delegate: SettingsCard {
        required property var modelData
        ctx: page.ctx
        collapsible: true
        open: page.openList.indexOf(modelData) >= 0
        title: modelData
        items: page.itemsOf(modelData)
        params: page.wp ? page.wp.params : null
        onToggled: page.toggle(modelData)
      }
    }
  }

  // ---------- a search: what it found, section by section, open ----------
  Column {
    width: parent.width
    spacing: Style.space(12)
    visible: page.searching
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
        title: modelData.group
        items: modelData.items
        params: page.wp ? page.wp.params : null
        showHidden: true
      }
    }
  }
}
