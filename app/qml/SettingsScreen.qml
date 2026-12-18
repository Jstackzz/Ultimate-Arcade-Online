import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs

// Settings in tabs (LB / RB): display, sound, controls (remapping the games' buttons and keys, per player), online and
// the ROM library.
Item {
    id: root
    property var app
    property int tab: 0
    property int row: 0
    // a page longer than the room above the prompt bar scrolls to keep its chosen line in sight
    onRowChanged: showRow()
    onTabChanged: rowsFlick.contentY = 0
    function showRow() {
        const it = list.itemAt(row)
        if (!it) return
        if (it.y < rowsFlick.contentY) rowsFlick.contentY = it.y
        else if (it.y + it.height > rowsFlick.contentY + rowsFlick.height)
            rowsFlick.contentY = it.y + it.height - rowsFlick.height
    }
    property int ctlPlayer: 0      // CONTROLS: whose buttons are shown (0, 1)
    property int listenAction: -1  // CONTROLS: the action waiting for a press
    readonly property var tabs: ["DISPLAY", "SOUND", "CONTROLS", "ONLINE", "LIBRARY"]
    readonly property bool onAction: tab === 2 && row >= 1 && row <= actionCount
    readonly property var prompts: input.listening ? [{action: "back", text: "Cancel"}]
        : onAction ? [{action: "tabLeft", text: "Tab"}, {action: "tabRight", text: "Tab"}, {action: "dpad", text: "Move"},
                      {action: "accept", text: "Remap"}, {action: "back", text: "Back"}]
        : [{action: "tabLeft", text: "Tab"}, {action: "tabRight", text: "Tab"},
           {action: "dpad", text: "Change"}, {action: "back", text: "Back"}]
    readonly property int actionCount: 7   // controls::kActions: HIGH PUNCH to START
    readonly property var scaleModes: ["fit", "stretch", "pixel"]

    readonly property var rowsByTab: [
        [
            {label: "Menus", kind: "choice", values: ["Window", "Full screen"], get: () => appSettings.menusFullscreen ? 1 : 0,
             set: (i) => appSettings.menusFullscreen = (i === 1)},
            {label: "Games", kind: "choice", values: ["Full screen", "Window"], get: () => appSettings.gamesFullscreen ? 0 : 1,
             set: (i) => appSettings.gamesFullscreen = (i === 0)},
            {label: "Picture", kind: "choice", values: ["4:3, as the arcade monitor", "Stretch to the screen", "Whole pixels"],
             get: () => Math.max(0, root.scaleModes.indexOf(appSettings.scaleMode)), set: (i) => appSettings.scaleMode = root.scaleModes[i]},
            {label: "Filter", kind: "choice", values: ["Sharp", "Smooth"], get: () => appSettings.smooth ? 1 : 0,
             set: (i) => appSettings.smooth = (i === 1)},
            {label: "Run-ahead (Arcade, Versus, Training)", kind: "choice",
             values: ["Off", "1 frame", "2 frames", "3 frames"],
             get: () => appSettings.runAhead, set: (i) => appSettings.runAhead = i,
             help: "The games answer a press 2 frames late on the fighter select and when moving, and 3 frames late for an " +
                   "attack. Run-ahead shows the game that many frames on, so a press shows that much sooner. 2 (the default) " +
                   "answers moves and the select screens at once, and attacks a frame later. 3 answers attacks at once too, " +
                   "but anything quicker loses the first frame of what it does. Online matches never run ahead."}
        ],
        [
            {label: "Game volume", kind: "slider", get: () => appSettings.volume, set: (v) => appSettings.volume = v},
            {label: "Menu attract volume", kind: "slider", get: () => appSettings.menuVolume, set: (v) => appSettings.menuVolume = v}
        ],
        [
            {label: "Player", kind: "choice", values: ["PLAYER 1", "PLAYER 2"], get: () => root.ctlPlayer,
             set: (i) => root.ctlPlayer = i}
        ].concat([0, 1, 2, 3, 4, 5, 6].map((a) => ({
            kind: "binding", action: a,
            label: input.bindings[0][a].name,
            pad: () => input.bindings[root.ctlPlayer][a].pad,
            keys: () => input.bindings[root.ctlPlayer][a].keys,
            act: () => {
                root.listenAction = a
                if (!input.listen(root.ctlPlayer, a)) {
                    root.listenAction = -1
                    root.app.toast(input.listenNote)
                }
            }
        }))).concat([
            {label: "Reset to defaults", kind: "action", act: () => {
                input.resetBindings(root.ctlPlayer)
                root.app.toast("PLAYER " + (root.ctlPlayer + 1) + ": BACK TO THE DEFAULTS")
            }}
        ]),
        [
            {label: "Account", kind: "info", value: () => online.state === "signedIn" ? online.account
                                                        : "Not signed in (ONLINE on a game's menu)"},
            {label: "Region", kind: "choice",
             values: ["North America", "South America", "Europe", "Middle East", "Africa", "Asia", "Oceania"],
             get: () => Math.max(0, ["na", "sa", "eu", "me", "af", "as", "oc"].indexOf(appSettings.region)),
             set: (i) => appSettings.region = ["na", "sa", "eu", "me", "af", "as", "oc"][i]},
            {label: "Highest ping to search with", kind: "choice", values: ["Any", "80 ms", "120 ms", "160 ms", "200 ms"],
             get: () => Math.max(0, [0, 80, 120, 160, 200].indexOf(appSettings.maxPing)),
             set: (i) => appSettings.maxPing = [0, 80, 120, 160, 200][i]},
            {label: "Search again after a series", kind: "choice", values: ["No", "Yes"],
             get: () => appSettings.searchAgain ? 1 : 0, set: (i) => appSettings.searchAgain = i === 1},
            {label: "Accept matches automatically", kind: "choice", values: ["No", "Yes"],
             get: () => appSettings.autoAccept ? 1 : 0, set: (i) => appSettings.autoAccept = i === 1,
             help: "No: a found match waits for you: ACCEPT or DECLINE (B held, or a right click, declines too; the search goes on). " +
                   "Yes: it is accepted at once."},
            {label: "Match found sound", kind: "choice", values: ["No", "Yes"],
             get: () => appSettings.foundSound ? 1 : 0, set: (i) => appSettings.foundSound = i === 1,
             help: "A chime when an opponent is found. Its level does not follow the games' volume."},
            {label: "Training while searching", kind: "choice", values: ["No", "Yes"],
             get: () => appSettings.trainWhileSearching ? 1 : 0, set: (i) => appSettings.trainWhileSearching = i === 1},
            {label: "Hide my IP address from opponents", kind: "choice",
             values: ["No", "Yes, unless the ping gets too high", "Yes, always"],
             get: () => !appSettings.hideIp ? 0 : appSettings.hideIpAlways ? 2 : 1,
             set: (i) => { appSettings.hideIp = i >= 1; appSettings.hideIpAlways = i === 2 },
             help: "The match goes through the server, so nobody sees your address, but the ping is higher. Unless the ping gets too high: " +
                   "over about 100 ms the server lets the two of you try each other directly, which shows your address. Always: never directly."},
            {label: "Input delay", kind: "choice", values: ["0 frames", "1 frame", "2 frames", "3 frames", "4 frames"],
             get: () => Math.min(4, appSettings.inputDelay), set: (i) => appSettings.inputDelay = i,
             help: "The least delay a match uses. 0 is the arcade's own feel: a match adds frames only when its ping needs them (about one " +
                   "per 33 ms of round trip, less one), and plays the larger of the two players' values. Direct Connect uses this value as it is."},
            {label: "Open the game port on the router (UPnP)", kind: "choice", values: ["No", "Yes"],
             get: () => appSettings.upnp ? 1 : 0, set: (i) => appSettings.upnp = i === 1,
             help: "Asks the router to forward the game port to this PC, so an opponent's packets get in even where hole punching " +
                   "would not. Without it, matches still connect by hole punching or through the server."},
            {label: "UPnP", kind: "info", value: () => upnp.status !== "" ? upnp.status : appSettings.upnp ? "not asked yet" : "off"},
            {label: "Game port (UDP)", kind: "text", value: () => String(appSettings.netPort),
             edit: () => root.app.keyboard("UDP port", String(appSettings.netPort), true, 5,
                                           (t) => { const p = parseInt(t); if (p > 1023 && p < 65536) appSettings.netPort = p })},
            {label: "Server", kind: "info", value: () => appSettings.server + "   ·   " +
                                                       (online.state === "offline" ? "offline" : online.onlineCount + " online")}
        ],
        [
            {label: "ROM folder", kind: "text", value: () => library.romDir, edit: () => folderDialog.open()},
            {label: "Check ROM sets again", kind: "action", act: () => { library.refresh(); root.app.toast(library.readyCount + " of 4 games ready") }},
            {label: "Mortal Kombat", kind: "info", value: () => library.games.length > 0 ? library.games[0].status : ""},
            {label: "Mortal Kombat II", kind: "info", value: () => library.games.length > 1 ? library.games[1].status : ""},
            {label: "Mortal Kombat 3", kind: "info", value: () => library.games.length > 2 ? library.games[2].status : ""},
            {label: "Ultimate MK3", kind: "info", value: () => library.games.length > 3 ? library.games[3].status : ""}
        ]
    ]
    readonly property var rows: rowsByTab[tab]
    // a line that explains the chosen row (a row's `help`), above the panel
    readonly property string help: rows[row] && rows[row].help ? rows[row].help : ""

    function setTab(i) { tab = (i + tabs.length) % tabs.length; row = 0 }
    function nav(a) {
        if (a === "tabLeft") { setTab(tab - 1); return }
        if (a === "tabRight") { setTab(tab + 1); return }
        if (input.listening) return  // (the mouse's: the hub keeps the controller's from the menus while a press is waited for)
        if (a === "back") { app.pop(); return }
        if (a === "up") { row = (row + rows.length - 1) % rows.length; return }
        if (a === "down") { row = (row + 1) % rows.length; return }
        const it = list.itemAt(row)
        if (it) it.nav(a)
    }

    Connections {
        target: input
        function onListened(result) {
            root.listenAction = -1
            if (result !== "") root.app.toast(result)
        }
    }
    Component.onDestruction: input.stopListening()

    FolderDialog {
        id: folderDialog
        title: "Your ROM folder (mk.zip, mk2.zip, mk3.zip, umk3.zip)"
        onAccepted: {
            let p = decodeURIComponent(selectedFolder.toString())
            p = p.replace(/^file:\/{3}/, "")
            appSettings.romDir = p
        }
    }

    Column {
        anchors.left: parent.left
        anchors.leftMargin: Theme.px(96)
        anchors.top: parent.top
        anchors.topMargin: Theme.px(70)
        spacing: Theme.px(22)
        GoldText {
            text: "SETTINGS"
            pixelSize: Theme.px(84)
            weight: Font.Black
            spacing: Theme.px(8)
        }
        Row {
            spacing: Theme.px(14)
            ButtonGlyph { action: "tabLeft"; size: Theme.px(34); anchors.verticalCenter: parent.verticalCenter }
            Repeater {
                model: root.tabs
                Rectangle {
                    required property string modelData
                    required property int index
                    width: tabText.implicitWidth + Theme.px(44)
                    height: Theme.px(52)
                    radius: Theme.px(6)
                    color: index === root.tab ? Theme.red : "#1a1412"
                    border.color: index === root.tab ? Theme.gold : Theme.line
                    Text {
                        id: tabText
                        anchors.centerIn: parent
                        text: parent.modelData
                        color: "white"
                        font.family: Theme.font
                        font.pixelSize: Theme.px(21)
                        font.weight: Font.Bold
                        font.letterSpacing: Theme.px(2)
                    }
                    Hit {
                        anchors.fill: parent
                        onClicked: root.setTab(parent.index)
                    }
                }
            }
            ButtonGlyph { action: "tabRight"; size: Theme.px(34); anchors.verticalCenter: parent.verticalCenter }
        }
    }

    // CONTROLS: whose controller and what the page does
    Text {
        visible: root.tab === 2
        anchors.left: panel.left
        anchors.bottom: panel.top
        anchors.bottomMargin: Theme.px(10)
        text: {
            const n = input.padNames
            const who = root.ctlPlayer < n.length ? n[root.ctlPlayer]
                      : root.ctlPlayer === 1 && n.length === 1 ? n[0] + " (no second controller)" : "no controller"
            return "PLAYER " + (root.ctlPlayer + 1) + "  \u00B7  " + who.toUpperCase() + (root.ctlPlayer === 0 ? "  \u00B7  KEYBOARD" : "")
        }
        color: Theme.dim
        font.family: Theme.font
        font.pixelSize: Theme.px(20)
        font.weight: Font.DemiBold
        font.letterSpacing: Theme.px(1.5)
    }
    Text {
        visible: root.tab === 2
        anchors.right: panel.right
        anchors.bottom: panel.top
        anchors.bottomMargin: Theme.px(10)
        text: "A: PRESS A NEW BUTTON OR KEY  \u00B7  B OR ESC CANCELS (HOLD B TO USE IT)  \u00B7  A TAKEN BUTTON SWAPS"
        color: Theme.faint
        font.family: Theme.font
        font.pixelSize: Theme.px(17)
        font.letterSpacing: Theme.px(1)
    }

    Text {
        visible: root.help !== ""
        anchors.left: panel.left
        anchors.right: panel.right
        anchors.bottom: panel.top
        anchors.bottomMargin: Theme.px(10)
        text: root.help
        wrapMode: Text.WordWrap
        color: Theme.dim
        font.family: Theme.font
        font.pixelSize: Theme.px(19)
        font.weight: Font.DemiBold
        font.letterSpacing: Theme.px(0.5)
    }

    Rectangle {
        id: panel
        anchors.horizontalCenter: parent.horizontalCenter
        y: Theme.px(330)
        width: Theme.px(1500)
        height: Math.min(rowsColumn.implicitHeight + Theme.px(50), root.height - y - Theme.px(100))
        radius: Theme.px(12)
        color: "#e0110d0c"
        border.color: Theme.line
        Flickable {
            id: rowsFlick
            anchors.fill: parent
            anchors.margins: Theme.px(25)
            contentHeight: rowsColumn.implicitHeight
            interactive: false   // the wheel and the d-pad move the chosen line; showRow() scrolls to it
            clip: true
        Column {
            id: rowsColumn
            width: rowsFlick.width
            spacing: Theme.px(6)
            Repeater {
                id: list
                model: root.rows
                Column {  // a line, with CONTROLS' columns' names above the first binding
                    id: line
                    required property var modelData
                    required property int index
                    width: parent.width
                    function nav(a) { return item.nav(a) }
                    Item {
                        visible: root.tab === 2 && line.index === 1
                        width: parent.width
                        height: visible ? Theme.px(30) : 0
                        Row {
                            anchors.right: parent.right
                            anchors.rightMargin: Theme.px(26)
                            spacing: Theme.px(20)
                            Text {
                                width: Theme.px(520)
                                text: "CONTROLLER"
                                color: Theme.faint
                                font.family: Theme.font; font.pixelSize: Theme.px(18); font.letterSpacing: Theme.px(2)
                            }
                            Text {
                                width: Theme.px(360)
                                text: "KEYBOARD"
                                color: Theme.faint
                                font.family: Theme.font; font.pixelSize: Theme.px(18); font.letterSpacing: Theme.px(2)
                            }
                        }
                    }
                    SettingRow {
                        id: item
                        current: index === root.row
                        compact: root.tab === 2
                        padChips: modelData.kind === "binding" ? modelData.pad() : []
                        keyChips: modelData.kind === "binding" ? modelData.keys() : []
                        hasKeys: root.ctlPlayer === 0
                        waiting: modelData.kind === "binding" && input.listening && root.listenAction === modelData.action
                        waitText: input.listenNote !== "" ? input.listenNote.toUpperCase()
                                  : "PRESS A BUTTON" + (root.ctlPlayer === 0 ? " OR A KEY" : "") + "..."
                        onHovered: root.row = index
                        onClicked: { root.row = index; root.nav("accept") }
                        label: modelData.label
                        kind: modelData.kind
                        values: modelData.values || []
                        choice: modelData.get && modelData.kind === "choice" ? modelData.get() : 0
                        amount: modelData.get && modelData.kind === "slider" ? modelData.get() : 0
                        value: modelData.value ? modelData.value() : ""
                        onChanged: (d) => {
                            if (modelData.kind === "choice")
                                modelData.set((modelData.get() + d + modelData.values.length) % modelData.values.length)
                            else if (modelData.kind === "slider")
                                modelData.set(Math.max(0, Math.min(100, modelData.get() + d * 5)))
                        }
                        onActivated: {
                            if (modelData.edit) modelData.edit()
                            else if (modelData.act) modelData.act()
                        }
                    }
                }
            }
        }
        }
    }
}
