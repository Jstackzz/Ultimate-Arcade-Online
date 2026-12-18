import QtQuick

// King of the Hill (docs/PROTOCOL.md 1.10.2): the spectators of the last match rate how its winner played, 0 to 10,
// once each, for the few seconds the server gives them (the lobby's `rating`). It shows over the watched match's game,
// where they are when it opens, and in the lobby's room: left and right change the number, A gives it, B lets it go.
Rectangle {
    id: root
    property int score: 5
    readonly property bool open: online.canRate
    readonly property var rating: online.lobby.rating || ({})
    visible: open
    width: Theme.px(680)
    height: col.implicitHeight + Theme.px(40)
    radius: Theme.px(10)
    color: "#ee100c0b"
    border.color: Theme.gold
    border.width: Theme.px(2)
    onOpenChanged: if (open) score = 5

    // true when it took the action (everything but the pause button while it is open)
    function nav(a) {
        if (!open) return false
        if (a === "left") score = Math.max(0, score - 1)
        else if (a === "right") score = Math.min(10, score + 1)
        else if (a === "accept" || a === "start") online.rate(score)
        else if (a === "back") online.rate(-1)
        return true
    }

    Column {
        id: col
        anchors.centerIn: parent
        spacing: Theme.px(12)
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "RATE " + String(root.rating.winner || "").toUpperCase() + "'S WIN"
            color: Theme.goldLight
            font.family: Theme.font
            font.pixelSize: Theme.px(26)
            font.weight: Font.Black
            font.letterSpacing: Theme.px(3)
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: Theme.px(26)
            Text {
                text: "‹"
                color: root.score > 0 ? Theme.gold : Theme.faint
                font.family: Theme.font
                font.pixelSize: Theme.px(46)
                font.weight: Font.Black
                anchors.verticalCenter: parent.verticalCenter
                Hit { anchors.fill: parent; anchors.margins: -Theme.px(10); onClicked: root.nav("left") }
            }
            GoldText {
                text: String(root.score)
                pixelSize: Theme.px(58)
                weight: Font.Black
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                text: "›"
                color: root.score < 10 ? Theme.gold : Theme.faint
                font.family: Theme.font
                font.pixelSize: Theme.px(46)
                font.weight: Font.Black
                anchors.verticalCenter: parent.verticalCenter
                Hit { anchors.fill: parent; anchors.margins: -Theme.px(10); onClicked: root.nav("right") }
            }
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: Theme.px(10)
            ButtonGlyph { action: "accept"; size: Theme.px(30); anchors.verticalCenter: parent.verticalCenter }
            Text {
                text: "GIVE RESPECT"
                color: Theme.text
                font.family: Theme.font
                font.pixelSize: Theme.px(19)
                font.weight: Font.Bold
                anchors.verticalCenter: parent.verticalCenter
                Hit { anchors.fill: parent; anchors.leftMargin: -Theme.px(40); onClicked: root.nav("accept") }
            }
            Item { width: Theme.px(16); height: 1 }
            ButtonGlyph { action: "back"; size: Theme.px(30); anchors.verticalCenter: parent.verticalCenter }
            Text {
                text: "SKIP"
                color: Theme.text
                font.family: Theme.font
                font.pixelSize: Theme.px(19)
                font.weight: Font.Bold
                anchors.verticalCenter: parent.verticalCenter
                Hit { anchors.fill: parent; anchors.leftMargin: -Theme.px(40); onClicked: root.nav("back") }
            }
            Item { width: Theme.px(16); height: 1 }
            Text {
                text: online.rateSeconds + " S"
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(19)
                font.weight: Font.DemiBold
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
}
