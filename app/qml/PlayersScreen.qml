import QtQuick
import QtQuick.Controls

// PLAYERS ONLINE: who is signed in to one game's room, what they are doing, and that game's chat room (the server
// keeps one per game, the last 50 lines). LB / RB go to another game's room. Reached from the online hub; live: the
// server sends the list again whenever it changes. Chat lines are typed with the keyboard or the on-screen keyboard.
Item {
    id: root
    objectName: "players"
    property var app
    property var game: ({})
    property int button: 0   // 0 SAY SOMETHING, 1 BACK
    property int first: 0    // the first player shown (up and down scroll a long list)
    readonly property var games: library.games
    readonly property bool signedIn: online.state === "signedIn"
    readonly property bool hasRooms: online.serverHas("players")
    readonly property bool shown: signedIn && hasRooms && online.playersGame === (game.id || "")
    readonly property var room: shown ? online.players : ({})
    readonly property var list: room.players || []
    readonly property var elsewhere: room.elsewhere || ({})
    readonly property var chatLines: shown ? online.playersChat : []
    readonly property int rowHeight: Theme.px(66)
    readonly property int visibleRows: 7
    readonly property var prompts: [{action: "accept", text: button === 0 ? "Say something" : "Back"},
                                    {action: "tabLeft", text: "Game"}, {action: "tabRight", text: "Game"},
                                    {action: "back", text: "Back"}]

    function shortName(id) { return id === "mk" ? "MK1" : String(id).toUpperCase() }
    function esc(t) { return String(t).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") }
    // how a status reads, and how it stands out: searching (someone to play) gold, matches red, a lobby tan
    function statusText(s) {
        return s === "searching_ranked" ? "SEARCHING: RANKED"
             : s === "searching_kasual" ? "SEARCHING: KASUAL"
             : s === "ranked_match" ? "IN A RANKED MATCH"
             : s === "kasual_match" ? "IN A KASUAL MATCH"
             : s === "lobby" ? "IN A LOBBY"
             : s === "game" ? "IN THE GAME"
             : s === "launcher" ? "IN A MENU"
             : String(s || "").toUpperCase()
    }
    function statusColor(s) {
        return String(s).indexOf("searching") === 0 ? Theme.gold
             : String(s).slice(-6) === "_match" ? Theme.bad
             : s === "lobby" ? "#c9a87a"
             : s === "game" ? Theme.good
             : Theme.dim
    }
    function openRoom() {
        if (signedIn && hasRooms && game.id && root.StackView.status !== StackView.Inactive) online.openPlayers(game.id)
    }
    function roomIndex() {
        for (let i = 0; i < games.length; i++) if (games[i].id === game.id) return i
        return 0
    }
    function switchGame(delta) {
        if (!games.length) return
        game = games[(roomIndex() + delta + games.length) % games.length]
        first = 0
    }
    function say() {
        app.keyboard("Say something to everyone in " + shortName(game.id), "", false, 200,
                     (t) => online.sayToPlayers(t), {keepCase: true})
    }
    function nav(a) {
        if (a === "tabLeft") switchGame(-1)
        else if (a === "tabRight") switchGame(1)
        else if (a === "left" || a === "right") button = 1 - button
        else if (a === "up") first = Math.max(0, first - 1)
        else if (a === "down") first = Math.max(0, Math.min(list.length - visibleRows, first + 1))
        else if (a === "back") app.pop()
        else if (a === "accept" || a === "start") { if (button === 0) say(); else app.pop() }
    }

    onGameChanged: openRoom()
    StackView.onActivated: openRoom()
    StackView.onDeactivated: online.closePlayers()
    Component.onDestruction: online.closePlayers()
    // signed in (or back on the server) while this screen is up: the room opens
    Connections {
        target: online
        function onChanged() { if (!online.playersGame) root.openRoom() }
    }
    onSignedInChanged: openRoom()
    onListChanged: first = Math.max(0, Math.min(first, list.length - visibleRows))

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
            text: "PLAYERS ONLINE"
            pixelSize: Theme.px(84)
            weight: Font.Black
            spacing: Theme.px(8)
        }
    }

    // the four games' rooms, with who is in each
    Row {
        anchors.right: parent.right
        anchors.rightMargin: Theme.px(96)
        anchors.top: parent.top
        anchors.topMargin: Theme.px(100)
        spacing: Theme.px(10)
        ButtonGlyph { action: "tabLeft"; size: Theme.px(34); anchors.verticalCenter: parent.verticalCenter }
        Repeater {
            model: root.games
            Rectangle {
                required property var modelData
                required property int index
                readonly property bool here: modelData.id === root.game.id
                readonly property int n: here ? (root.room.count !== undefined ? root.room.count : 0)
                                              : (root.elsewhere[modelData.id] || 0)
                width: tabText.implicitWidth + Theme.px(40)
                height: Theme.px(52)
                radius: Theme.px(26)
                color: here ? "#3a1714" : "#d0100c0b"
                border.color: here ? Theme.gold : Theme.line
                border.width: Theme.px(2)
                Text {
                    id: tabText
                    anchors.centerIn: parent
                    text: root.shortName(modelData.id) + (root.shown ? "   " + parent.n : "")
                    color: parent.here ? Theme.goldLight : Theme.dim
                    font.family: Theme.font
                    font.pixelSize: Theme.px(22)
                    font.weight: Font.Bold
                    font.letterSpacing: Theme.px(2)
                }
                Hit {
                    anchors.fill: parent
                    onClicked: root.switchGame(parent.index - root.roomIndex())
                }
            }
        }
        ButtonGlyph { action: "tabRight"; size: Theme.px(34); anchors.verticalCenter: parent.verticalCenter }
    }

    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: Theme.px(250)
        spacing: Theme.px(30)

        // who is on
        Rectangle {
            width: Theme.px(700)
            height: Theme.px(580)
            radius: Theme.px(12)
            color: "#e0110d0c"
            border.color: Theme.line
            clip: true
            Text {
                id: listTitle
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.margins: Theme.px(30)
                text: "PLAYERS"
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(20)
                font.weight: Font.Bold
                font.letterSpacing: Theme.px(3)
            }
            Text {
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: Theme.px(30)
                visible: root.shown && root.list.length > root.visibleRows
                text: (root.first + 1) + "-" + Math.min(root.list.length, root.first + root.visibleRows) + " OF " + root.list.length
                color: Theme.faint
                font.family: Theme.font
                font.pixelSize: Theme.px(18)
                font.weight: Font.DemiBold
                font.letterSpacing: Theme.px(2)
            }
            Item {
                id: rows
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: listTitle.bottom
                anchors.topMargin: Theme.px(16)
                anchors.leftMargin: Theme.px(30)
                anchors.rightMargin: Theme.px(30)
                height: root.visibleRows * (root.rowHeight + Theme.px(6))
                clip: true
                Column {
                    width: parent.width
                    y: -root.first * (root.rowHeight + Theme.px(6))
                    spacing: Theme.px(6)
                    Behavior on y { NumberAnimation { duration: 120 } }
                    Repeater {
                        model: root.list
                        Rectangle {
                            required property var modelData
                            readonly property bool me: modelData.name === online.account
                            width: parent.width
                            height: root.rowHeight
                            radius: Theme.px(8)
                            color: me ? "#2a1714" : "#1a1412"
                            border.color: me ? Theme.goldDeep : Theme.line
                            border.width: Theme.px(1)
                            Column {
                                anchors.left: parent.left
                                anchors.leftMargin: Theme.px(20)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: Theme.px(1)
                                Text {
                                    text: modelData.name.toUpperCase() + (parent.parent.me ? "   (YOU)" : "")
                                    color: Theme.text
                                    font.family: Theme.font
                                    font.pixelSize: Theme.px(26)
                                    font.weight: Font.Bold
                                    font.letterSpacing: Theme.px(2)
                                }
                                Text {
                                    visible: text !== ""
                                    text: (modelData.title || "").toUpperCase()
                                    color: Theme.dim
                                    font.family: Theme.font
                                    font.pixelSize: Theme.px(16)
                                    font.weight: Font.DemiBold
                                    font.letterSpacing: Theme.px(1)
                                }
                            }
                            Text {
                                anchors.right: parent.right
                                anchors.rightMargin: Theme.px(20)
                                anchors.verticalCenter: parent.verticalCenter
                                text: root.statusText(modelData.status)
                                color: root.statusColor(modelData.status)
                                font.family: Theme.font
                                font.pixelSize: Theme.px(20)
                                font.weight: Font.Black
                                font.letterSpacing: Theme.px(2)
                            }
                        }
                    }
                }
            }
            // what there is to say when there is no list
            Text {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.margins: Theme.px(50)
                visible: !root.shown || root.list.length === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: !root.hasRooms && root.signedIn ? "THIS SERVER HAS NO PLAYERS ONLINE YET."
                    : !root.signedIn ? (online.state === "offline" ? "OFFLINE. THE APP CONNECTS BY ITSELF."
                                                                   : "SIGN IN TO SEE WHO IS ONLINE AND TO CHAT.")
                    : "LOADING..."
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(22)
                font.weight: Font.Bold
                font.letterSpacing: Theme.px(2)
            }
            Text {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: Theme.px(30)
                visible: root.shown
                elide: Text.ElideRight
                text: {
                    const n = root.room.count || 0
                    const parts = [n === 1 ? "1 PLAYER ONLINE HERE" : n + " PLAYERS ONLINE HERE"]
                    for (const g of root.games) {
                        const k = root.elsewhere[g.id] || 0
                        if (g.id !== root.game.id && k > 0) parts.push(k + " IN " + root.shortName(g.id))
                    }
                    return parts.join("   ·   ")
                }
                color: Theme.faint
                font.family: Theme.font
                font.pixelSize: Theme.px(17)
                font.weight: Font.DemiBold
                font.letterSpacing: Theme.px(1)
            }
        }

        // the game's chat room
        Rectangle {
            width: Theme.px(700)
            height: Theme.px(580)
            radius: Theme.px(12)
            color: "#e0110d0c"
            border.color: Theme.line
            clip: true
            Text {
                id: chatTitle
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.margins: Theme.px(30)
                text: "CHAT  ·  " + root.shortName(root.game.id)
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(20)
                font.weight: Font.Bold
                font.letterSpacing: Theme.px(3)
            }
            Text {
                anchors.centerIn: parent
                width: parent.width - Theme.px(100)
                visible: root.shown && root.chatLines.length === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: "NOBODY HAS SAID ANYTHING HERE LATELY. SAY HI, OR LOOK FOR A MATCH."
                color: Theme.faint
                font.family: Theme.font
                font.pixelSize: Theme.px(20)
                font.weight: Font.DemiBold
                font.letterSpacing: Theme.px(1)
            }
            Column {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: Theme.px(30)
                spacing: Theme.px(6)
                Repeater {
                    model: root.chatLines.slice(-11)
                    Text {
                        required property var modelData
                        width: parent.width
                        wrapMode: Text.WordWrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                        // plain text from other players: nothing in it is ever markup
                        text: "<font color='" + Theme.faint + "'>" + Qt.formatTime(new Date(modelData.ts * 1000), "hh:mm") +
                              "</font>  <font color='" + (modelData.from === online.account ? Theme.gold : Theme.goldLight) +
                              "'><b>" + root.esc(modelData.from) + "</b></font>  " + root.esc(modelData.text)
                        textFormat: Text.StyledText
                        color: Theme.text
                        font.family: Theme.font
                        font.pixelSize: Theme.px(19)
                    }
                }
            }
        }
    }

    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.px(110)
        spacing: Theme.px(24)
        ModeButton {
            label: "SAY SOMETHING"
            current: root.button === 0
            locked: !root.shown
            onHovered: root.button = 0
            onClicked: { root.button = 0; root.nav("accept") }
        }
        ModeButton {
            label: "BACK"
            current: root.button === 1
            onHovered: root.button = 1
            onClicked: { root.button = 1; root.nav("accept") }
        }
    }
}
