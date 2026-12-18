import QtQuick
import QtQuick.Controls

// Tournaments of 8 or 16 for one game: the open ones to join, quick join (the one nearest to full), join by code, or make
// one (size, single or double elimination, private with a password). A tournament starts when it is full or its creator
// starts it with 4 or more; its room (TournamentRoomScreen) takes over once the player is in.
Item {
    id: root
    objectName: "tournaments"
    property var app
    property var game: ({})
    property int row: 0
    property int sizeChoice: 0      // 8, 16
    property int formatChoice: 0    // single, double elimination
    property int privateChoice: 0   // off, on
    readonly property var tour: online.tournaments
    readonly property bool signedIn: online.state === "signedIn"
    readonly property bool hasFeature: tour.available
    readonly property var shown: tour.list.filter(t => t.game === root.game.id)
    readonly property int actions: 6
    readonly property int rows: actions + shown.length
    readonly property var prompts: [{action: "accept", text: "Select"}, {action: "option", text: "Refresh"},
                                    {action: "back", text: "Back"}]

    function refresh() { if (game.id) tour.refresh(game.id) }
    Component.onCompleted: refresh()
    StackView.onActivated: refresh()
    Timer { interval: 4000; repeat: true; running: root.StackView.status === StackView.Active; onTriggered: root.refresh() }

    function needFeature() {
        if (hasFeature) return false
        app.toast("This server has no tournaments yet")
        return true
    }
    function create() {
        if (needFeature()) return
        tour.create(game.id, sizeChoice === 1 ? 16 : 8, formatChoice === 1, privateChoice === 1)
    }
    function joinByCode() {
        if (needFeature()) return
        app.keyboard("Tournament code (5 letters and digits)", "", false, 5, (code) => {
            if (code.trim().length !== 5) { app.toast("A tournament code has 5 letters and digits"); return }
            app.keyboard("Its password (leave empty if it has none)", "", false, 32,
                         (pw) => tour.join(code.trim(), pw), {keepCase: true})
        })
    }
    function activate(i) {
        if (i === 3) create()
        else if (i === 4) { if (!needFeature()) tour.quick(game.id) }
        else if (i === 5) joinByCode()
        else if (i >= actions) {
            const t = shown[i - actions]
            if (!t) return
            if (t.state !== "open") app.toast("That tournament has started")
            else if (t.players >= t.size) app.toast("That tournament is full")
            else if (t.locked) app.keyboard("Password for " + t.name, "", false, 32, (pw) => tour.join(t.id, pw), {keepCase: true})
            else tour.join(t.id, "")
        }
    }
    function change(d) {
        if (row === 0) sizeChoice = (sizeChoice + d + 2) % 2
        else if (row === 1) formatChoice = (formatChoice + d + 2) % 2
        else if (row === 2) privateChoice = (privateChoice + d + 2) % 2
    }
    function nav(a) {
        if (a === "up") row = (row + rows - 1) % rows
        else if (a === "down") row = (row + 1) % rows
        else if (a === "left" && row < 3) change(-1)
        else if (a === "right" && row < 3) change(1)
        else if (a === "back") app.pop()
        else if (a === "option") { refresh(); app.toast("Tournaments refreshed") }
        else if (a === "accept" || a === "start") {
            if (row < 3) change(1)
            else activate(row)
        }
    }

    Column {
        anchors.left: parent.left
        anchors.leftMargin: Theme.px(96)
        anchors.top: parent.top
        anchors.topMargin: Theme.px(70)
        spacing: Theme.px(6)
        Text {
            text: (root.game.title || "").toUpperCase() + "  ·  ONLINE"
            color: Theme.dim
            font.family: Theme.font
            font.pixelSize: Theme.px(22)
            font.weight: Font.Bold
            font.letterSpacing: Theme.px(4)
        }
        GoldText {
            text: "TOURNAMENTS"
            pixelSize: Theme.px(84)
            weight: Font.Black
            spacing: Theme.px(8)
        }
    }
    AccountChip {
        game: root.game.id
        anchors.right: parent.right
        anchors.rightMargin: Theme.px(96)
        anchors.top: parent.top
        anchors.topMargin: Theme.px(96)
    }

    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: Theme.px(260)
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.px(120)
        width: Theme.px(1240)
        radius: Theme.px(12)
        color: "#e0110d0c"
        border.color: Theme.line
        clip: true
        Flickable {
            id: flick
            anchors.fill: parent
            anchors.margins: Theme.px(30)
            contentHeight: list.implicitHeight
            interactive: false
            contentY: Math.max(0, Math.min(contentHeight - height, root.row * Theme.px(78) - height / 2))
            Behavior on contentY { NumberAnimation { duration: 120 } }
            Column {
                id: list
                width: flick.width
                spacing: Theme.px(8)
                Text {
                    bottomPadding: Theme.px(4)
                    text: "MAKE ONE"
                    color: Theme.dim
                    font.family: Theme.font
                    font.pixelSize: Theme.px(20)
                    font.weight: Font.Bold
                    font.letterSpacing: Theme.px(3)
                }
                SettingRow {
                    current: root.row === 0
                    label: "Players"
                    kind: "choice"
                    values: ["8", "16"]
                    choice: root.sizeChoice
                    compact: true
                    onChanged: (d) => { root.row = 0; root.change(d) }
                    onHovered: root.row = 0
                    onClicked: { root.row = 0; root.nav("accept") }
                }
                SettingRow {
                    current: root.row === 1
                    label: "Format"
                    kind: "choice"
                    values: ["SINGLE ELIMINATION", "DOUBLE ELIMINATION"]
                    choice: root.formatChoice
                    compact: true
                    onChanged: (d) => { root.row = 1; root.change(d) }
                    onHovered: root.row = 1
                    onClicked: { root.row = 1; root.nav("accept") }
                }
                SettingRow {
                    current: root.row === 2
                    label: "Private (a password is made up)"
                    kind: "choice"
                    values: ["OFF", "ON"]
                    choice: root.privateChoice
                    compact: true
                    onChanged: (d) => { root.row = 2; root.change(d) }
                    onHovered: root.row = 2
                    onClicked: { root.row = 2; root.nav("accept") }
                }
                Repeater {
                    model: ["Make the tournament", "Quick join: the one nearest to full", "Join by code"]
                    SettingRow {
                        required property string modelData
                        required property int index
                        current: root.row === index + 3
                        onHovered: root.row = index + 3
                        onClicked: { root.row = index + 3; root.nav("accept") }
                        label: modelData
                        kind: "action"
                        compact: true
                    }
                }
                Text {
                    topPadding: Theme.px(16)
                    bottomPadding: Theme.px(6)
                    text: !root.signedIn ? "SIGN IN TO SEE AND JOIN TOURNAMENTS"
                        : !root.hasFeature ? "THIS SERVER HAS NO TOURNAMENTS YET"
                        : root.shown.length ? "OPEN TOURNAMENTS" : "NO TOURNAMENT FOR THIS GAME RIGHT NOW: MAKE ONE"
                    color: Theme.dim
                    font.family: Theme.font
                    font.pixelSize: Theme.px(20)
                    font.weight: Font.Bold
                    font.letterSpacing: Theme.px(3)
                }
                Repeater {
                    model: root.shown
                    SettingRow {
                        required property var modelData
                        required property int index
                        current: root.row === index + root.actions
                        onHovered: root.row = index + root.actions
                        onClicked: { root.row = index + root.actions; root.nav("accept") }
                        label: (modelData.locked ? "🔒 " : "") + modelData.name
                        kind: "info"
                        compact: true
                        value: modelData.id + "   ·   " + modelData.players + "/" + modelData.size + " PLAYERS" +
                               "   ·   " + (modelData.double ? "DOUBLE" : "SINGLE") +
                               "   ·   " + (modelData.state === "open" ? (modelData.players >= modelData.size ? "FULL" : "OPEN") : "UNDER WAY")
                    }
                }
                Text {
                    width: list.width
                    topPadding: Theme.px(18)
                    wrapMode: Text.WordWrap
                    text: "A tournament starts when it is full, or when its creator starts it with 4 players or more (empty " +
                          "places are byes). Every match is first to 2 round wins. When your match is ready you have 90 " +
                          "seconds to press READY: a player who is not ready forfeits."
                    color: Theme.dim
                    font.family: Theme.font
                    font.pixelSize: Theme.px(19)
                }
            }
        }
    }
}
