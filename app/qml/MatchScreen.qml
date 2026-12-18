import QtQuick
import QtQuick.Controls

// Ranked or Kasual for one game: the search runs as soon as this opens; MATCH FOUND comes up over it; the match plays
// in the game's window, which stays for the series (AfterMatch.qml: Kasual rematches as long as both want, a ranked set
// to 3 wins, its next match starting by itself, then the set's outcome and the Elo it moved). This screen shows the same
// panel (it is what is under the game's window, and what shows once that has closed), with the search that opens it.
Item {
    id: root
    property var app
    property var game: ({})
    property bool ranked: false
    readonly property var prompts: panel.prompts

    function start() {
        if (online.phase === "idle" && !panel.seriesOn) {
            panel.guard()
            online.search(root.game.id, root.ranked)
        }
    }
    Component.onCompleted: start()

    function leave() { panel.leave() }
    function nav(a) { panel.nav(a) }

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
            text: root.ranked ? "RANKED" : "KASUAL"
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

    AfterMatch {
        id: panel
        anchors.centerIn: parent
        anchors.verticalCenterOffset: Theme.px(50)
        game: root.game
        ranked: root.ranked
        counts: online.gameCounts
        onCloseRequested: root.app.pop()
        onSearchAgain: online.search(root.game.id, root.ranked)
    }
}
