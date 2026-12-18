import QtQuick
import QtQuick.Controls

// The lobby's host picks who to invite: the players who are free in this lobby's game (in its menus, in no lobby,
// match or search), asked of the server every few seconds while this screen is up. A invites; the player gets a card
// wherever they are, and the host hears each answer as a message. The server limits it: 4 open invites at a time, and
// a player who declined or let one run out is not invited by the same host again for 30 seconds.
Item {
    id: root
    objectName: "invite"
    property var app
    property var game: ({})
    property int row: 0
    readonly property var players: online.invitable
    readonly property int rows: Math.max(1, players.length)
    readonly property var prompts: [{action: "accept", text: "Invite"}, {action: "option", text: "Refresh"},
                                    {action: "back", text: "Back"}]

    function refresh() { online.refreshInvitable() }
    Component.onCompleted: refresh()
    StackView.onActivated: refresh()
    Timer { interval: 3000; repeat: true; running: root.StackView.status === StackView.Active; onTriggered: root.refresh() }
    onPlayersChanged: row = Math.max(0, Math.min(row, rows - 1))

    // the lobby is gone: nothing to invite to
    Connections {
        target: online
        function onLobbyChanged() {
            if (!online.lobby.id && root.StackView.status === StackView.Active) root.app.pop()
        }
    }

    function nav(a) {
        if (a === "up") row = (row + rows - 1) % rows
        else if (a === "down") row = (row + 1) % rows
        else if (a === "back") app.pop()
        else if (a === "option") { refresh(); app.toast("Refreshed") }
        else if (a === "accept" || a === "start") {
            const p = players[row]
            if (!p) return
            if (p.invited) app.toast(p.name + " has your invite already: wait for the answer")
            else online.invite(p.name)
        }
    }

    Column {
        anchors.left: parent.left
        anchors.leftMargin: Theme.px(96)
        anchors.top: parent.top
        anchors.topMargin: Theme.px(70)
        spacing: Theme.px(6)
        Text {
            text: (root.game.title || "").toUpperCase() + "  ·  " + (online.lobby.name || "LOBBY").toUpperCase()
            color: Theme.dim
            font.family: Theme.font
            font.pixelSize: Theme.px(22)
            font.weight: Font.Bold
            font.letterSpacing: Theme.px(4)
        }
        GoldText {
            text: "INVITE A PLAYER"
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
                    width: list.width
                    wrapMode: Text.WordWrap
                    bottomPadding: Theme.px(6)
                    text: root.players.length
                          ? "FREE TO PLAY " + (root.game.title || "").toUpperCase() + " RIGHT NOW"
                          : "NOBODY IS FREE TO INVITE RIGHT NOW. A PLAYER CAN BE INVITED WHILE THEY ARE IN " +
                            (root.game.title || "THIS GAME").toUpperCase() + "'S MENUS: NOT IN A LOBBY, A MATCH OR A SEARCH."
                    color: Theme.dim
                    font.family: Theme.font
                    font.pixelSize: Theme.px(20)
                    font.weight: Font.Bold
                    font.letterSpacing: Theme.px(2)
                }
                Repeater {
                    model: root.players
                    SettingRow {
                        required property var modelData
                        required property int index
                        current: root.row === index
                        onHovered: root.row = index
                        onClicked: { root.row = index; root.nav("accept") }
                        label: modelData.name
                        badge: modelData.title
                        kind: "info"
                        value: modelData.invited ? "INVITED" : "INVITE"
                    }
                }
            }
        }
    }
}
