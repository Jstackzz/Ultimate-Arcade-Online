import QtQuick
import QtQuick.Controls

// Inside a lobby: its code, who is in it and who is ready, the chat. When both players are ready the server counts
// down three seconds and the match starts (the game screen comes up by itself, and goes again after the match).
// Everyone else in it watches: each match plays in their game window from the players' start (WATCH and PLAY change
// places). King of the Hill (lobby.koth): the winner stays on as the king, the loser goes to the back of the line and
// the first in line plays the king next; those in line watch meanwhile, and rate each win they saw (RatePanel).
Item {
    id: root
    property var app
    property var game: ({})
    property int index: 0
    readonly property var lobby: online.lobby
    readonly property bool practice: lobby.mode === "sparring"
    readonly property bool koth: lobby.koth === true
    // a private match (1.10.4): its two players alone, one on one; its matches after the first are a Kasual series' (the
    // game's window shows its REMATCH and LEAVE: AfterMatch.qml), and no one watches
    readonly property bool duel: lobby.duel === true
    readonly property var members: lobby.members || []
    readonly property var chatLines: lobby.chat || []
    readonly property var me: members.find(m => m.name === online.account) || ({})
    readonly property bool spectating: me.spectator === true
    readonly property int myLine: koth && me.line ? me.line : 0
    readonly property bool inMatch: lobby.state === "in_match"
    readonly property var players: members.filter(m => !m.spectator)
    readonly property string king: koth ? (lobby.king || "") : ""
    // the other player, for "press Ready to face ..."
    readonly property string opponent: {
        const o = players.find(m => m.name !== online.account)
        return o ? o.name : ""
    }
    // King of the Hill's order: the king, the challenger, the line, then whoever only watches
    readonly property var shownMembers: {
        if (!koth) return members
        const rank = (m) => m.name === king && !m.spectator ? 0 : !m.spectator ? 1 : m.line ? 1 + m.line : 1000
        return members.slice().sort((a, b) => rank(a) - rank(b))
    }
    readonly property bool compact: shownMembers.length > 5
    // the host can invite players who are free (INVITE: the server's list of them, InviteScreen)
    readonly property bool canInvite: members.some(m => m.name === online.account && m.host) && online.serverHas("invite") &&
                                      (!duel || players.length < 2)  // (no invite goes out once it has its two players)
    // MK3D's lobby actions (MenuBridge::lobbyActions): a player readies; King of the Hill's line is joined and left, a
    // player steps aside to watch; in a plain lobby a spectator takes a free place (PLAY) and a player watches instead
    readonly property var buttons: {
        const b = []
        // a private match with nobody in it yet: INVITE first, it is what the host is here for
        if (duel && canInvite) b.push("INVITE")
        if (!spectating) b.push(online.lobbyReady ? "NOT READY" : "READY")
        if (koth) b.push(!spectating ? "WATCH" : myLine > 0 ? "LEAVE LINE" : "GET IN LINE")
        else if (duel) { /* no watching: the room is for the two */ }
        else if (spectating && players.length < 2 && !inMatch) b.push("PLAY")
        else if (!spectating && !inMatch && !practice) b.push("WATCH")
        b.push("CHAT")
        if (canInvite && !duel) b.push("INVITE")
        b.push("LEAVE")
        return b
    }
    onButtonsChanged: if (index >= buttons.length) index = buttons.length - 1
    readonly property var prompts: rate.open ? [{action: "dpad", text: "Rate"}, {action: "accept", text: "Give respect"},
                                                {action: "back", text: "Skip"}]
                                             : [{action: "accept", text: "Select"}, {action: "back", text: "Leave"}]

    // the lobby is gone (left, or the server closed it): back to the list
    Connections {
        target: online
        function onLobbyChanged() {
            if (!online.lobby.id && root.StackView.status === StackView.Active) root.app.pop()
        }
    }

    function nav(a) {
        if (rate.nav(a)) return  // the rating of the win just watched, while it is open
        if (a === "left") index = (index + buttons.length - 1) % buttons.length
        else if (a === "right") index = (index + 1) % buttons.length
        else if (a === "back") online.leaveLobby()
        else if (a === "accept" || a === "start") {
            const b = buttons[Math.min(index, buttons.length - 1)]
            if (b === "CHAT") app.keyboard("Say something", "", false, 120, (t) => online.chat(t), {keepCase: true})
            else if (b === "INVITE") app.push("invite", {game: root.game})
            else if (b === "LEAVE") online.leaveLobby()
            else if (b === "WATCH" || b === "LEAVE LINE") online.setRole("spectator")
            else if (b === "PLAY" || b === "GET IN LINE") online.setRole("player")
            else online.setReady(!online.lobbyReady)
        }
    }

    // what is going on, for this player (MK3D's LobbyPage)
    function statusText() {
        const r = lobby.rating
        if (lobby.starts_in !== undefined && lobby.starts_in !== null)
            return "THE MATCH STARTS IN " + Math.ceil(lobby.starts_in)
        if (inMatch) {
            if (koth && myLine === 1) return "A MATCH IS ON  ·  YOU ARE NEXT: YOU PLAY ITS WINNER"
            return spectating ? "A MATCH IS ON  ·  IT PLAYS IN YOUR GAME" : "A MATCH IS ON"
        }
        if (koth && r && online.rateSeconds > 0)
            return "SPECTATORS ARE RATING " + String(r.winner).toUpperCase() + "'S WIN  ·  THE NEXT MATCH IN " +
                   online.rateSeconds + " S AT MOST"
        let t
        if (koth) {
            if (!spectating && king === online.account)
                t = opponent ? "YOU ARE THE KING (" + lobby.streak + " IN A ROW): READY TO FACE " + opponent.toUpperCase()
                             : "YOU ARE THE KING: WAITING FOR A CHALLENGER"
            else if (!spectating)
                t = king ? "YOU ARE UP AGAINST THE KING, " + king.toUpperCase() + ": READY" : "READY TO PLAY"
            else if (myLine === 1) t = "YOU ARE NEXT: YOU PLAY THE WINNER OF THIS MATCH"
            else if (myLine > 1) t = "YOU ARE NUMBER " + myLine + " IN LINE"
            else t = "YOU ARE WATCHING: GET IN LINE TO PLAY THE KING"
            if (!spectating && online.readySeconds >= 0)
                t += "  ·  " + online.readySeconds + " S TO READY"
            return t
        }
        if (duel) {
            if (players.length < 2)
                return lobby.private === false ? "WAITING FOR A SECOND PLAYER  ·  IT IS LISTED, OR GIVE A FRIEND THE CODE"
                                               : "WAITING FOR YOUR FRIEND  ·  GIVE THEM THE CODE, OR INVITE THEM"
            return "BOTH READY STARTS THE MATCH  ·  THE SCORE GOES ON FROM MATCH TO MATCH"
        }
        if (players.length < 2) return spectating ? "YOU ARE WATCHING  ·  WAITING FOR A SECOND PLAYER" : "WAITING FOR A SECOND PLAYER"
        return spectating ? "YOU ARE WATCHING  ·  EACH MATCH PLAYS IN YOUR GAME" : "BOTH READY STARTS THE MATCH"
    }
    // a member's place: King of the Hill's king, the next in line, ...
    function memberStatus(m) {
        if (koth) {
            if (!m.spectator && m.name === king)
                return m.ready ? "KING  ·  READY" : lobby.streak > 0 ? "KING  ·  " + lobby.streak + " WINS" : "KING"
            if (!m.spectator) return m.ready ? "READY" : "NOT READY"
            if (m.line === 1) return "NEXT"
            if (m.line > 1) return "IN LINE " + m.line
            return "WATCHING"
        }
        return m.spectator ? "WATCHING" : m.ready ? "READY" : "NOT READY"
    }

    Column {
        anchors.left: parent.left
        anchors.leftMargin: Theme.px(96)
        anchors.top: parent.top
        anchors.topMargin: Theme.px(70)
        spacing: Theme.px(6)
        Text {
            text: (root.game.title || "").toUpperCase() + "  ·  " +
                  (root.practice ? "ONLINE PRACTICE" : root.koth ? "KING OF THE HILL" : root.duel ? "PRIVATE MATCH" : "LOBBY")
            color: Theme.dim
            font.family: Theme.font
            font.pixelSize: Theme.px(22)
            font.weight: Font.Bold
            font.letterSpacing: Theme.px(4)
        }
        GoldText {
            text: (root.lobby.name || "LOBBY").toUpperCase()
            pixelSize: Theme.px(68)
            weight: Font.Black
            spacing: Theme.px(5)
        }
    }
    // the code, to give a friend
    Rectangle {
        anchors.right: parent.right
        anchors.rightMargin: Theme.px(96)
        anchors.top: parent.top
        anchors.topMargin: Theme.px(80)
        width: codeCol.implicitWidth + Theme.px(60)
        height: codeCol.implicitHeight + Theme.px(30)
        radius: Theme.px(10)
        color: "#e0110d0c"
        border.color: Theme.gold
        border.width: Theme.px(2)
        Column {
            id: codeCol
            anchors.centerIn: parent
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "CODE"
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(18)
                font.weight: Font.Bold
                font.letterSpacing: Theme.px(4)
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: root.lobby.id || ""
                color: Theme.goldLight
                font.family: Theme.font
                font.pixelSize: Theme.px(root.duel ? 68 : 52)  // a private match is told to a friend by its code
                font.weight: Font.Black
                font.letterSpacing: Theme.px(8)
            }
        }
    }

    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: Theme.px(250)
        spacing: Theme.px(30)

        // players, then the line and whoever watches
        Rectangle {
            width: Theme.px(700)
            height: Theme.px(560)
            radius: Theme.px(12)
            color: "#e0110d0c"
            border.color: Theme.line
            clip: true
            Column {
                anchors.fill: parent
                anchors.margins: Theme.px(30)
                spacing: Theme.px(root.compact ? 8 : 14)
                Text {
                    width: parent.width
                    wrapMode: Text.WordWrap
                    text: root.statusText()
                    color: Theme.gold
                    font.family: Theme.font
                    font.pixelSize: Theme.px(root.koth ? 21 : 24)
                    font.weight: Font.Bold
                    font.letterSpacing: Theme.px(2)
                }
                Repeater {
                    model: root.shownMembers
                    Rectangle {
                        required property var modelData
                        width: parent.width
                        height: Theme.px(root.compact ? 52 : 84)
                        radius: Theme.px(8)
                        color: modelData.name === online.account ? "#2a1714" : "#1a1412"
                        border.color: modelData.ready ? Theme.good
                                    : root.koth && !modelData.spectator && modelData.name === root.king ? Theme.gold
                                    : Theme.line
                        border.width: Theme.px(2)
                        RankBadge {
                            id: memberBadge
                            anchors.left: parent.left
                            anchors.leftMargin: Theme.px(14)
                            anchors.verticalCenter: parent.verticalCenter
                            title: modelData.title
                            h: Theme.px(root.compact ? 34 : 54)
                        }
                        Column {
                            anchors.left: memberBadge.right
                            anchors.leftMargin: Theme.px(memberBadge.visible ? 16 : 22)
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: Theme.px(2)
                            Text {
                                text: modelData.name.toUpperCase() + (modelData.host ? "   ♛" : "")
                                color: Theme.text
                                font.family: Theme.font
                                font.pixelSize: Theme.px(root.compact ? 22 : 28)
                                font.weight: Font.Bold
                                font.letterSpacing: Theme.px(2)
                            }
                            Text {
                                visible: !root.compact
                                text: [root.koth ? "RESPECT " + (modelData.respect || 0) : "",
                                       modelData.ping !== undefined && modelData.ping !== null ? "PING " + modelData.ping + " MS" : ""]
                                      .filter(s => s !== "").join("   ·   ")
                                color: Theme.dim
                                font.family: Theme.font
                                font.pixelSize: Theme.px(17)
                                font.weight: Font.DemiBold
                            }
                        }
                        Text {
                            anchors.right: parent.right
                            anchors.rightMargin: Theme.px(22)
                            anchors.verticalCenter: parent.verticalCenter
                            text: root.memberStatus(modelData)
                            color: modelData.ready ? Theme.good
                                 : root.koth && !modelData.spectator && modelData.name === root.king ? Theme.gold
                                 : root.koth && modelData.line === 1 ? Theme.goldLight
                                 : Theme.faint
                            font.family: Theme.font
                            font.pixelSize: Theme.px(root.compact ? 19 : 22)
                            font.weight: Font.Black
                            font.letterSpacing: Theme.px(2)
                        }
                    }
                }
            }
        }

        // chat (the server's own lines, as who is king now, without a name)
        Rectangle {
            width: Theme.px(560)
            height: Theme.px(560)
            radius: Theme.px(12)
            color: "#e0110d0c"
            border.color: Theme.line
            clip: true
            Text {
                id: chatTitle
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.margins: Theme.px(30)
                text: "CHAT"
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(20)
                font.weight: Font.Bold
                font.letterSpacing: Theme.px(3)
            }
            Column {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: Theme.px(30)
                spacing: Theme.px(6)
                Repeater {
                    model: root.chatLines.slice(-12)
                    Text {
                        required property var modelData
                        width: parent.width
                        wrapMode: Text.WordWrap
                        text: modelData.from ? "<b>" + modelData.from + "</b>  " + modelData.text.replace(/</g, "&lt;")
                                             : modelData.text.replace(/</g, "&lt;")
                        textFormat: Text.StyledText
                        color: modelData.from ? Theme.text : Theme.gold
                        font.family: Theme.font
                        font.pixelSize: Theme.px(19)
                        font.italic: !modelData.from
                    }
                }
            }
        }
    }

    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.px(120)
        spacing: Theme.px(24)
        visible: !rate.open
        Repeater {
            model: root.buttons
            ModeButton {
                required property string modelData
                required property int index
                label: modelData
                current: index === root.index
                onHovered: root.index = index
                onClicked: { root.index = index; root.nav("accept") }
                // Ready waits for the game to be back from the last match (played or watched)
                locked: modelData === "READY" && (online.gameBusy || root.inMatch)
            }
        }
    }

    // King of the Hill: the win just watched, rated (in place of the buttons while it is open)
    RatePanel {
        id: rate
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.px(100)
    }
}
