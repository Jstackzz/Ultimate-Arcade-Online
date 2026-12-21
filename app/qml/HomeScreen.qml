import QtQuick
import QtQuick.Controls

// The main menu: the four games in a carousel (the selected one's attract mode plays in its card and behind
// everything), and under them what to do with it.
Item {
    id: root
    property var app
    property int gameIndex: 3
    property int row: 0        // 0 the carousel, 1 the modes
    property int modeIndex: 0
    readonly property var games: library.games
    readonly property var game: games.length ? games[gameIndex] : ({})

    readonly property var modes: [
        {id: "arcade", label: "ARCADE", tag: "1P"},
        {id: "versus", label: "VERSUS", tag: "2P"},
        {id: "online", label: "ONLINE", tag: ""},
        {id: "training", label: "TRAINING", tag: "1P"},
        {id: "settings", label: "SETTINGS", tag: ""},
        {id: "quit", label: "QUIT", tag: ""}
    ]
    readonly property var prompts: row === 0
        ? [{action: "dpad", text: "Game"}, {action: "accept", text: "Choose"}, {action: "option", text: "Settings"},
           {action: "back", text: "Title"}]
        : [{action: "tabLeft", text: "Prev game"}, {action: "tabRight", text: "Next game"},
           {action: "accept", text: "Select"}, {action: "back", text: "Games"}]

    function selectGame(i) {
        if (!games.length) return
        gameIndex = (i + games.length) % games.length
        app.preview(game.ready ? game.set : "")
    }
    function activate(m) {
        if (m.locked) { app.toast(m.label + " is coming in the next build"); return }
        if (m.id === "settings") { app.push("settings", {}); return }
        if (m.id === "quit") { app.confirmQuit(); return }
        if (!game.ready) { app.toast(game.status); return }
        if (m.id === "arcade" || m.id === "versus" || m.id === "training") app.startGame(game.set, m.id)
        else if (m.id === "online") app.push("online", {game: game})
    }
    function nav(a) {
        if (a === "tabLeft") { selectGame(gameIndex - 1); return }
        if (a === "tabRight") { selectGame(gameIndex + 1); return }
        if (a === "option") { app.push("settings", {}); return }
        if (row === 0) {
            if (a === "left") selectGame(gameIndex - 1)
            else if (a === "right") selectGame(gameIndex + 1)
            else if (a === "down" || a === "accept" || a === "start") row = 1
            else if (a === "back") app.pop()
        } else {
            if (a === "left") modeIndex = (modeIndex + modes.length - 1) % modes.length
            else if (a === "right") modeIndex = (modeIndex + 1) % modes.length
            else if (a === "up" || a === "back") row = 0
            else if (a === "accept" || a === "start") activate(modes[modeIndex])
        }
    }
    // the mouse: the wheel turns the carousel; a hover or a click on a card or a mode is that choice, then A on it
    function wheel(d) { selectGame(gameIndex + d) }
    function pickGame(i) { row = 0; selectGame(i) }
    function pickMode(i) { row = 1; modeIndex = i }
    StackView.onActivated: app.preview(game.ready ? game.set : "")
    Component.onCompleted: {
        // start on the last ready game (UMK3 when all four are there)
        for (let i = games.length - 1; i >= 0; i--)
            if (games[i].ready) { gameIndex = i; break }
    }

    // --- top bar
    Row {
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.leftMargin: Theme.px(64)
        anchors.topMargin: Theme.px(40)
        spacing: Theme.px(16)
        GoldText {
            text: "ULTIMATE"
            pixelSize: Theme.px(36)
            weight: Font.Black
            spacing: Theme.px(4)
            glow: false
        }
        Text {
            text: "ARCADE ONLINE"
            color: Theme.text
            font.family: Theme.font
            font.pixelSize: Theme.px(22)
            font.weight: Font.Bold
            font.letterSpacing: Theme.px(6)
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    Row {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.rightMargin: Theme.px(64)
        anchors.topMargin: Theme.px(48)
        spacing: Theme.px(28)
        Text {
            text: "🎮 " + (input.padCount > 0 ? input.padCount + (input.padCount > 1 ? " CONTROLLERS" : " CONTROLLER")
                                               : "KEYBOARD")
            color: Theme.dim
            font.family: Theme.font
            font.pixelSize: Theme.px(18)
            font.weight: Font.DemiBold
            font.letterSpacing: Theme.px(1)
        }
        // the server sign-in, not only the name saved on this PC (that one stays when a sign-in is lost, and looked like
        // one): green and the account once signed in; a click on it otherwise opens the sign-in
        Item {
            id: signInState
            readonly property bool signedIn: online.state === "signedIn"
            readonly property bool signingIn: !signedIn && (online.waiting || (online.state === "connecting" && online.remembered))
            width: stateRow.implicitWidth
            height: stateRow.implicitHeight
            Row {
                id: stateRow
                spacing: Theme.px(10)
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Theme.px(12)
                    height: width
                    radius: width / 2
                    color: signInState.signedIn ? Theme.good : signInState.signingIn ? Theme.gold : Theme.bad
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: text !== ""
                    text: signInState.signedIn ? online.account : appSettings.playerName
                    color: signInState.signedIn ? Theme.gold : Theme.dim
                    font.family: Theme.font
                    font.pixelSize: Theme.px(20)
                    font.weight: Font.Bold
                    font.letterSpacing: Theme.px(2)
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !signInState.signedIn
                    text: signInState.signingIn ? "SIGNING IN..."
                        : online.signedInElsewhere ? "SIGNED IN ELSEWHERE"
                        : online.state === "offline" && online.remembered ? "OFFLINE"
                        : "NOT SIGNED IN"
                    color: signInState.signingIn ? Theme.dim : Theme.text
                    font.family: Theme.font
                    font.pixelSize: Theme.px(18)
                    font.weight: Font.DemiBold
                    font.letterSpacing: Theme.px(1)
                }
            }
            MouseArea {
                anchors.fill: parent
                enabled: !signInState.signedIn && !signInState.signingIn
                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                onClicked: root.app.push("signin", {next: "", nextProps: {}})
            }
        }
    }

    // --- the selected game
    Column {
        anchors.left: parent.left
        anchors.leftMargin: Theme.px(96)
        anchors.top: parent.top
        anchors.topMargin: Theme.px(150)
        spacing: Theme.px(10)
        GoldText {
            text: (root.game.title || "").toUpperCase()
            pixelSize: Theme.px(68)
            weight: Font.Black
            spacing: Theme.px(3)
        }
        Text {
            text: (root.game.year || "") + "   ·   " + (root.game.board || "")
            color: Theme.dim
            font.family: Theme.font
            font.pixelSize: Theme.px(22)
            font.weight: Font.DemiBold
            font.letterSpacing: Theme.px(3)
        }
        Text {
            text: root.game.blurb || ""
            color: Theme.text
            font.family: Theme.font
            font.pixelSize: Theme.px(22)
        }
        Text {
            text: root.game.ready ? "●  READY" : "●  " + (root.game.status || "").toUpperCase()
            color: root.game.ready ? Theme.good : Theme.bad
            font.family: Theme.font
            font.pixelSize: Theme.px(17)
            font.weight: Font.Bold
            font.letterSpacing: Theme.px(2)
        }
    }

    // --- the carousel
    ListView {
        id: carousel
        anchors.left: parent.left
        anchors.right: parent.right
        y: Theme.px(400)
        height: Theme.px(420)
        orientation: ListView.Horizontal
        model: root.games
        currentIndex: root.gameIndex
        spacing: -Theme.px(10)
        interactive: false
        highlightMoveDuration: 260
        preferredHighlightBegin: width / 2 - Theme.px(220)
        preferredHighlightEnd: width / 2 + Theme.px(220)
        highlightRangeMode: ListView.StrictlyEnforceRange
        delegate: GameCard {
            required property var modelData
            required property int index
            game: modelData
            current: index === root.gameIndex
            live: current && root.game.ready
            artRevision: root.app ? root.app.artRevision : 0
            onHovered: root.pickGame(index)
            onClicked: { root.pickGame(index); root.nav("accept") }
        }
    }

    // --- the modes
    Row {
        id: modeRow
        anchors.horizontalCenter: parent.horizontalCenter
        y: Theme.px(880)
        spacing: Theme.px(22)
        opacity: root.row === 1 ? 1 : 0.75
        Repeater {
            model: root.modes
            ModeButton {
                required property var modelData
                required property int index
                label: modelData.label
                tag: modelData.tag
                locked: !!modelData.locked
                current: root.row === 1 && index === root.modeIndex
                onHovered: root.pickMode(index)
                onClicked: { root.pickMode(index); root.nav("accept") }
            }
        }
    }
}
