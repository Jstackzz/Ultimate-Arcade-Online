import QtQuick

// A lobby invite, over whatever screen the player is on: who invited them, to which lobby of which game. A accepts
// (joins the lobby, wherever the player was: a game of their own is left first), B declines; ignored, it runs out
// (the server says when, 45 s). It takes the controller while it shows, as MATCH FOUND does. While a game is being
// played (its keys go to the game) the card waits for the pause menu; the invite has a toast to say so.
Item {
    id: root
    anchors.fill: parent
    property var app
    property int index: 0
    property bool joining: false  // ACCEPT sent: the lobby's room comes up when the server says the player is in
    readonly property var invite: online.invitation
    readonly property var inviteGame: library.game(invite.game || "") || ({})
    visible: !!invite.invite  // in the launcher's window: a game plays in its own
    onVisibleChanged: if (visible) index = 0

    function nav(a) {
        if (a === "left" || a === "right") index = 1 - index
        else if (a === "back") answer(false)
        else if (a === "accept" || a === "start") answer(index === 0)
    }
    function answer(accept) {
        if (accept) {
            if (app.gameOpen) app.leaveGame()  // a local game ends: the lobby's match takes the emulator
            joining = true
            joinGuard.restart()
        }
        online.answerInvite(accept)
    }

    Timer { id: joinGuard; interval: 10000; onTriggered: root.joining = false }
    Timer {
        id: showRoom
        interval: 120
        // the lobby screens of the lobbies list put the room up themselves: only the others need it
        onTriggered: if (root.app.screenName !== "lobby" && root.app.screenName !== "game")
                         root.app.push("lobby", {game: library.game(online.lobby.game)})
    }
    Connections {
        target: online
        function onLobbyChanged() {
            if (root.joining && online.lobby.id) {
                root.joining = false
                showRoom.restart()
            }
        }
        function onInviteReceived() {
            if (!root.visible) root.app.toast(online.invitation.from + " invited you to a lobby: pause to answer")
        }
    }

    Rectangle { anchors.fill: parent; color: "#b8000000" }
    MouseBack { modal: true }  // a right click is B: decline
    Rectangle {
        anchors.centerIn: parent
        width: Theme.px(860)
        height: col.implicitHeight + Theme.px(80)
        radius: Theme.px(14)
        color: Theme.panel
        border.color: Theme.gold
        border.width: Theme.px(3)
        Column {
            id: col
            anchors.centerIn: parent
            spacing: Theme.px(16)
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: ("LOBBY INVITE  ·  " + (root.inviteGame.title || root.invite.game || "") +
                       (root.invite.koth ? "  ·  KING OF THE HILL" : "")).toUpperCase()
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(22)
                font.weight: Font.Bold
                font.letterSpacing: Theme.px(4)
            }
            GoldText {
                anchors.horizontalCenter: parent.horizontalCenter
                text: String(root.invite.from || "").toUpperCase() + " INVITES YOU"
                pixelSize: Theme.px(56)
                weight: Font.Black
                spacing: Theme.px(5)
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: !!root.invite.title
                text: String(root.invite.title || "").toUpperCase()
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(20)
                font.weight: Font.DemiBold
                font.letterSpacing: Theme.px(2)
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(implicitWidth, parent.width - Theme.px(60))
                elide: Text.ElideRight
                text: String(root.invite.name || "").toUpperCase() + "   ·   CODE " + (root.invite.lobby || "")
                color: Theme.text
                font.family: Theme.font
                font.pixelSize: Theme.px(30)
                font.weight: Font.Bold
                font.letterSpacing: Theme.px(2)
            }
            Item { width: 1; height: Theme.px(6) }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: Theme.px(24)
                ModeButton {
                    label: "ACCEPT"
                    current: root.index === 0
                    onHovered: root.index = 0
                    onClicked: { root.index = 0; root.nav("accept") }
                }
                ModeButton {
                    label: "DECLINE"
                    current: root.index === 1
                    onHovered: root.index = 1
                    onClicked: { root.index = 1; root.nav("accept") }
                }
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: online.inviteSeconds + " S"
                color: online.inviteSeconds <= 5 ? Theme.bad : Theme.gold
                font.family: Theme.font
                font.pixelSize: Theme.px(26)
                font.weight: Font.Bold
            }
        }
    }
}
