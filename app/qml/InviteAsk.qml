import QtQuick

// A lobby invite as a card: who invited the player, to which lobby of which game, ACCEPT and DECLINE, the seconds left.
// The card both programs show (InviteCard.qml over the launcher's screens, SearchOverlay.qml over a local game in the
// game's window); what an answer does is theirs (answered). It takes no answer in its first moments, nor while a button
// or key pressed before it came up is still held (QuietStart.qml), so what the player was pressing in a fight cannot
// answer it. A accepts, B declines, left and right choose.
Item {
    id: root
    anchors.fill: parent
    property bool asking: false            // the card is up
    property var invite: ({})              // online.invitation: from, title, game, koth, name, lobby, invite
    property int seconds: 0                // online.inviteSeconds
    property var held: () => false         // a button or key is down (InputHub.anyHeld)
    readonly property var inviteGame: library.game(invite.game || "") || ({})
    property int index: 0
    readonly property bool quietNow: quiet.quiet
    signal answered(bool accept)           // ACCEPT (true) or DECLINE

    visible: asking
    onAskingChanged: if (asking) index = 0

    QuietStart { id: quiet; active: root.asking; held: root.held }

    function nav(a) {
        if (!asking || quietNow) return
        if (a === "left" || a === "right") index = 1 - index
        else if (a === "back") answered(false)
        else if (a === "accept" || a === "start") answered(index === 0)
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
                text: ((root.invite.duel ? "PRIVATE MATCH INVITE  ·  " : "LOBBY INVITE  ·  ") +
                       (root.inviteGame.title || root.invite.game || "") +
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
            RankBadge {  // the inviter's rank
                anchors.horizontalCenter: parent.horizontalCenter
                title: root.invite.title
                h: Theme.px(52)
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
                opacity: root.quietNow ? 0.45 : 1  // dimmed until it takes an answer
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
                text: root.seconds + " S"
                color: root.seconds <= 5 ? Theme.bad : Theme.gold
                font.family: Theme.font
                font.pixelSize: Theme.px(26)
                font.weight: Font.Bold
            }
        }
    }
}
