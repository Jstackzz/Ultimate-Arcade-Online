import QtQuick

// A Ranked or Kasual search, over a local game in the game's window (Training while it searches: SearchTraining.qml).
// While it searches: a line at the bottom with its time and how to cancel it (the pause menu's CANCEL SEARCH). Once a
// match is found: OPPONENT FOUND over the game, which pauses under it (GameScreen), the card the launcher shows too
// (OpponentFound.qml: ACCEPT or DECLINE, B held declines; accepted for the player, it says so, then connecting), then,
// for a match nobody asks about (a lobby's or a tournament's, found while Training is open), whom it is against until
// it takes the window over. What the server says of the search meanwhile (back in the queue, nobody accepted in time)
// shows here as in the launcher.
Item {
    id: root
    anchors.fill: parent
    readonly property string phase: online.phase
    readonly property bool searching: phase === "searching"
    // a match found and on its way: the card has the controls, the game waits under it
    readonly property bool matchUp: phase === "found" || phase === "connecting" || phase === "starting"
    readonly property var opponent: online.found.opponent || ({})
    // a lobby invite (a local game only: the server sends none to a player in a match): its card pauses the game as
    // a match found does, and waits while one is found (what is found goes first)
    readonly property bool inviteUp: !matchUp && !!online.invitation.invite
    // a card has the buttons and the game waits under it
    readonly property bool cardUp: matchUp || inviteUp

    // the screen's buttons while a card is up are the card's (true: taken)
    function nav(a) {
        if (!cardUp) return false
        if (card.visible) card.nav(a)
        else if (inviteCard.visible) inviteCard.nav(a)
        return true
    }
    Connections {
        target: online
        function onNotice(text) { if (root.visible && (root.searching || root.matchUp)) toast.show(text) }
    }

    // the set that just ended (AfterMatch.qml shows it between two matches, and for a moment before the search that
    // goes on takes the window over with Training): its outcome and the Elo it moved, up for a while
    SeriesText { id: words; series: online.series; account: online.account }
    property bool setShown: false
    readonly property bool setOver: words.over
    function showSet() {
        setShown = setOver
        if (setOver) setTimer.restart()
    }
    onSetOverChanged: showSet()
    Timer { id: setTimer; interval: 25000; onTriggered: root.setShown = false }
    Component.onCompleted: showSet()   // Training came up after the set: it is over already
    Rectangle {
        // (only a ranked set has an Elo; the hub keeps the last set until the player searches by hand)
        visible: root.setShown && root.searching && !root.matchUp && words.eloText !== ""
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: Theme.px(14)
        width: setRow.implicitWidth + Theme.px(40)
        height: Theme.px(64)
        radius: Theme.px(8)
        color: "#e0100c0b"
        border.color: Theme.gold
        Row {
            id: setRow
            anchors.centerIn: parent
            spacing: Theme.px(18)
            Column {
                anchors.verticalCenter: parent.verticalCenter
                Text {
                    text: words.outcomeText
                    color: Theme.goldLight
                    font.family: Theme.font
                    font.pixelSize: Theme.px(20)
                    font.weight: Font.Black
                    font.letterSpacing: Theme.px(2)
                }
                Text {
                    text: words.eloText
                    color: Theme.text
                    font.family: Theme.font
                    font.pixelSize: Theme.px(17)
                    font.weight: Font.Bold
                    font.letterSpacing: Theme.px(1)
                }
            }
            Row {
                visible: words.rankChanged
                anchors.verticalCenter: parent.verticalCenter
                spacing: Theme.px(10)
                RankBadge { anchors.verticalCenter: parent.verticalCenter; title: words.myElo ? words.myElo.title_before : ""; h: Theme.px(40) }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: words.rankUp ? "RANK UP ▶" : "RANK DOWN ▶"
                    color: words.rankUp ? Theme.good : Theme.bad
                    font.family: Theme.font
                    font.pixelSize: Theme.px(20)
                    font.weight: Font.Black
                    font.letterSpacing: Theme.px(2)
                }
                RankBadge { anchors.verticalCenter: parent.verticalCenter; title: words.myElo ? words.myElo.title_after : ""; h: Theme.px(40) }
            }
        }
    }

    // searching: since when, and how to stop it
    Rectangle {
        visible: root.searching
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.px(10)
        width: searchRow.implicitWidth + Theme.px(36)
        height: Theme.px(44)
        radius: Theme.px(8)
        color: "#d8100c0b"
        border.color: Theme.gold
        Row {
            id: searchRow
            anchors.centerIn: parent
            spacing: Theme.px(12)
            Text {
                text: "●"
                color: Theme.red
                font.pixelSize: Theme.px(18)
                anchors.verticalCenter: parent.verticalCenter
                SequentialAnimation on opacity {
                    running: root.searching
                    loops: Animation.Infinite
                    NumberAnimation { from: 1; to: 0.25; duration: 600 }
                    NumberAnimation { from: 0.25; to: 1; duration: 600 }
                }
            }
            Text {
                text: {
                    const s = online.searchSeconds
                    const g = library.game(online.searchGame)
                    return "SEARCHING  ·  " + (online.searchRanked ? "RANKED " : "KASUAL ") + (g.tag || "").toUpperCase() +
                           "  ·  " + Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0")
                }
                color: Theme.text
                font.family: Theme.font
                font.pixelSize: Theme.px(19)
                font.weight: Font.Bold
                font.letterSpacing: Theme.px(2)
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                text: "·   CANCEL:"
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(17)
                font.weight: Font.DemiBold
                anchors.verticalCenter: parent.verticalCenter
            }
            ButtonGlyph { action: "pause"; size: Theme.px(28); anchors.verticalCenter: parent.verticalCenter }
            Text {
                text: "MENU"
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(17)
                font.weight: Font.DemiBold
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }

    // a match found: the accept screen (ACCEPT, DECLINE; then waiting for the other, then connecting)
    OpponentFound {
        id: card
        stage: online.matchStage
        found: online.found
        gameTitle: (library.game(online.searchGame) || {}).title || ""
        secondsLeft: online.acceptSeconds
        secondsTotal: online.found.accept_timeout || 20
        held: () => input.anyHeld()
        onAccepted: online.accept()
        onDeclined: online.declineAndSearchOn()   // the search goes on: only CANCEL SEARCH ends it
    }

    // a lobby invite: ACCEPT joins it (the launcher ends this game and brings its room up: InviteCard.qml), DECLINE
    InviteAsk {
        id: inviteCard
        asking: root.inviteUp
        invite: online.invitation
        seconds: online.inviteSeconds
        held: () => input.anyHeld()
        onAnswered: (accept) => online.answerInvite(accept)
    }

    // a match nobody asked about (a lobby's, a tournament's): whom against, until the match takes the window over
    Item {
        anchors.fill: parent
        visible: root.matchUp && !card.visible
        Rectangle { anchors.fill: parent; color: "#d8000000" }
        Rectangle {
            anchors.centerIn: parent
            width: Theme.px(860)
            height: acceptedCol.implicitHeight + Theme.px(80)
            radius: Theme.px(14)
            color: Theme.panel
            border.color: Theme.gold
            border.width: Theme.px(3)
            Column {
                id: acceptedCol
                anchors.centerIn: parent
                spacing: Theme.px(18)
                GoldText {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "MATCH FOUND"
                    pixelSize: Theme.px(72)
                    weight: Font.Black
                    spacing: Theme.px(6)
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: root.opponent.name ? "VS  " + root.opponent.name.toUpperCase() : "AN OPPONENT IS READY"
                    color: Theme.text
                    font.family: Theme.font
                    font.pixelSize: Theme.px(34)
                    font.weight: Font.Bold
                    font.letterSpacing: Theme.px(2)
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Theme.px(760)
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: online.phaseText.toUpperCase()
                    color: Theme.gold
                    font.family: Theme.font
                    font.pixelSize: Theme.px(22)
                    font.weight: Font.Bold
                    font.letterSpacing: Theme.px(2)
                }
            }
        }
    }

    Toast { id: toast }
}
