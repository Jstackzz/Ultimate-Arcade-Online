import QtQuick
import QtQuick.Controls

// Ranked or Kasual for one game: the search runs as soon as this opens; MATCH FOUND comes up over it; the match plays
// in the game screen; back here, the series: Kasual rematches as long as both want, a ranked set to 3 wins (its next
// match starts by itself), then the set's outcome and the Elo it moved.
Item {
    id: root
    property var app
    property var game: ({})
    property bool ranked: false
    property int index: 0
    readonly property string phase: online.phase
    readonly property var series: online.series
    readonly property var result: online.result
    readonly property bool seriesOn: series.state === "between" || series.state === "playing"
    readonly property bool seriesOver: series.state === "over"
    readonly property bool searching: phase === "searching"
    readonly property bool busy: ["found", "connecting", "starting", "playing", "reporting", "finishing"].indexOf(phase) >= 0
    readonly property var buttons: seriesOn ? (series.ranked ? ["LEAVE SET"] : ["REMATCH", "LEAVE"])
                                 : searching || busy ? ["CANCEL"]
                                 : ["SEARCH AGAIN", "BACK"]
    // while a search runs only B does anything (it cancels); A has nothing to select
    readonly property bool waiting: searching || busy
    readonly property var prompts: waiting ? [{action: "back", text: "Cancel"}]
                                 : [{action: "accept", text: "Select"}, {action: "back", text: "Back"}]
    // presses in the first moments of a search are ignored: a double press of the button that started it must not
    // cancel it (and a cancelled search is another to start, and another wait)
    readonly property int guardMs: 750
    property double guardUntil: 0
    onSearchingChanged: if (searching) guardUntil = Date.now() + guardMs

    function start() {
        if (online.phase === "idle" && !seriesOn) {
            guardUntil = Date.now() + guardMs
            online.search(root.game.id, root.ranked)
        }
    }
    Component.onCompleted: start()

    function choose(label) {
        if (label === "REMATCH") online.rematch()
        else if (label === "LEAVE" || label === "LEAVE SET") online.leaveSeries(true)  // the set ends, the search goes on
        else if (label === "CANCEL") online.cancelSearch()
        else if (label === "SEARCH AGAIN") {
            guardUntil = Date.now() + guardMs
            online.clearResult()
            online.search(root.game.id, root.ranked)
        }
        else if (label === "BACK") leave()
    }
    function leave() {
        if (searching || busy) online.cancelSearch()
        online.leaveSeries(false)  // out of the screen: the set ends and nothing searches
        online.clearResult()
        app.pop()
    }
    function nav(a) {
        if (Date.now() < guardUntil) return
        if (waiting && a !== "back") return  // A, start and the rest do nothing while it searches
        index = Math.min(index, buttons.length - 1)
        if (a === "left") index = (index + buttons.length - 1) % buttons.length
        else if (a === "right") index = (index + 1) % buttons.length
        else if (a === "back") leave()
        else if (a === "accept" || a === "start") choose(buttons[index])
    }
    // back to the first button when the set of buttons changes, not each time the hub re-reads the series (every second
    // while a rematch is offered: the chosen LEAVE would jump back to REMATCH)
    readonly property string buttonSet: buttons.join("|")
    onButtonSetChanged: index = 0

    function outcomeText() {
        const o = series.outcome
        const me = online.account
        if (o === "won") return series.winner === me ? "YOU WON THE SET" : "YOU LOST THE SET"
        if (o === "forfeit") return series.left === me ? "YOU LEFT THE SET: A LOSS" : "THEY LEFT: THE SET IS YOURS"
        if (o === "void") return "THE SET DID NOT COUNT"
        if (o === "timeout") return "NO REMATCH IN TIME"
        return "THE SERIES IS OVER"
    }
    // this player's Elo and rank before and after the set (series.elo[name], once a ranked set is over), and whether the
    // rank changed: the badges and RANK UP or RANK DOWN show it (the rank is the server's word; the direction is the
    // Elo's, as a set win only ever raises a title and a loss lowers it)
    readonly property var myElo: seriesOver ? ((series.elo || ({}))[online.account] || null) : null
    readonly property bool rankChanged: !!myElo && !!myElo.title_before && !!myElo.title_after &&
                                        myElo.title_before !== myElo.title_after
    readonly property bool rankUp: rankChanged && myElo.delta >= 0
    // the rank change stays up for a while: the search after a set (Settings, Search again) is on at once, and its
    // screen would otherwise hide it
    property bool rankShown: false
    onRankChangedChanged: {
        rankShown = rankChanged
        if (rankChanged) rankTimer.restart()
    }
    Timer { id: rankTimer; interval: 25000; onTriggered: root.rankShown = false }
    function eloText() {
        const e = (series.elo || {})[online.account]
        if (!e) return ""
        const d = e.delta > 0 ? "+" + e.delta : String(e.delta)
        return "ELO " + e.before + " → " + e.after + "  (" + d + ")"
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

    Rectangle {
        anchors.centerIn: parent
        anchors.verticalCenterOffset: Theme.px(50)
        width: Theme.px(1200)
        height: Theme.px(560)
        radius: Theme.px(14)
        color: "#e0110d0c"
        border.color: Theme.line
        border.width: Theme.px(2)

        Column {
            anchors.centerIn: parent
            width: parent.width - Theme.px(100)
            spacing: Theme.px(20)

            // what is going on, in big letters
            GoldText {
                anchors.horizontalCenter: parent.horizontalCenter
                text: root.searching ? "SEARCHING"
                    : root.phase === "connecting" || root.phase === "starting" ? "CONNECTING"
                    : root.phase === "reporting" || root.phase === "finishing" ? "MATCH OVER"
                    : root.seriesOver ? root.outcomeText()
                    : root.seriesOn ? (root.result.you_won === true ? "YOU WIN" : root.result.you_won === false ? "YOU LOSE" : "NEXT MATCH")
                    : root.result.you_won === true ? "YOU WIN" : root.result.you_won === false ? "YOU LOSE"
                    : "READY"
                pixelSize: Theme.px(64)
                weight: Font.Black
                spacing: Theme.px(5)
            }
            // the line under it
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: {
                    if (root.searching) {
                        const s = online.searchSeconds
                        const c = online.gameCounts[root.game.id] || {}
                        return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0") + "   ·   " +
                               (c.searching || 0) + " SEARCHING THIS GAME"
                    }
                    if (root.busy) return online.phaseText.toUpperCase()
                    if (root.seriesOver) return root.eloText()
                    if (root.seriesOn) {
                        const score = "YOU " + (root.series.you || 0) + " – " + (root.series.them || 0) + " " +
                                      (root.series.opponent || "").toUpperCase()
                        return root.series.ranked ? score + "   ·   FIRST TO " + (root.series.need || 3) : score
                    }
                    return online.phaseText.toUpperCase()
                }
                color: Theme.text
                font.family: Theme.font
                font.pixelSize: Theme.px(26)
                font.weight: Font.Bold
                font.letterSpacing: Theme.px(2)
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                visible: text !== ""
                text: {
                    if (root.seriesOn && root.series.state === "between") {
                        const t = online.seriesSeconds
                        if (root.series.ranked) return "THE NEXT MATCH STARTS ONCE YOU BOTH ARE BACK  ·  " + t + " S"
                        if (root.series.you_ready) return "WAITING FOR " + (root.series.opponent || "THEM").toUpperCase() + "  ·  " + t + " S"
                        if (root.series.them_ready) return (root.series.opponent || "THEY").toUpperCase() + " WANTS A REMATCH  ·  " + t + " S"
                        return "REMATCH?  ·  " + t + " S"
                    }
                    if (root.searching && root.seriesOver && root.rankShown) return root.outcomeText() + "   ·   " + root.eloText()
                    if (root.searching && root.ranked) return "RANKED: YOU MEET PLAYERS NEAR YOUR ELO FIRST, THEN ANYONE"
                    if (root.seriesOver || (!root.busy && !root.searching)) return "SEARCH AGAIN, OR GO BACK TO THE ONLINE MENU"
                    return ""
                }
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(20)
                font.weight: Font.DemiBold
                font.letterSpacing: Theme.px(1)
            }
            // a pulse while searching; in a series the opponent's badge; after a set the rank, if it changed
            Item {
                width: parent.width
                height: Theme.px(76)
                RankBadge {
                    anchors.centerIn: parent
                    visible: root.seriesOn && !root.searching && !root.busy && !!root.series.opponent_title &&
                             !(root.rankChanged && root.rankShown)
                    title: root.series.opponent_title
                    h: Theme.px(60)
                }
                Row {
                    anchors.centerIn: parent
                    visible: root.rankChanged && root.rankShown
                    spacing: Theme.px(30)
                    RankBadge { anchors.verticalCenter: parent.verticalCenter; title: root.myElo ? root.myElo.title_before : ""; h: Theme.px(60) }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: root.rankUp ? "RANK UP  ▶" : "RANK DOWN  ▶"
                        color: root.rankUp ? Theme.good : Theme.bad
                        font.family: Theme.font
                        font.pixelSize: Theme.px(36)
                        font.weight: Font.Black
                        font.letterSpacing: Theme.px(4)
                    }
                    RankBadge { anchors.verticalCenter: parent.verticalCenter; title: root.myElo ? root.myElo.title_after : ""; h: Theme.px(60) }
                }
                Row {
                    anchors.centerIn: parent
                    spacing: Theme.px(18)
                    visible: (root.searching || root.busy) && !(root.rankChanged && root.rankShown)
                    Repeater {
                        model: 5
                        Rectangle {
                            required property int index
                            width: Theme.px(18)
                            height: width
                            radius: width / 2
                            color: Theme.red
                            SequentialAnimation on opacity {
                                loops: Animation.Infinite
                                running: root.searching || root.busy
                                PauseAnimation { duration: index * 140 }
                                NumberAnimation { from: 0.2; to: 1; duration: 350 }
                                NumberAnimation { from: 1; to: 0.2; duration: 350 }
                                PauseAnimation { duration: (4 - index) * 140 }
                            }
                        }
                    }
                }
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: Theme.px(24)
                Repeater {
                    model: root.buttons
                    ModeButton {
                        required property string modelData
                        required property int index
                        label: modelData
                        current: index === root.index && !root.waiting
                        onHovered: if (!root.waiting) root.index = index
                        // while it searches the one button, CANCEL, is B's (A does nothing then)
                        onClicked: { root.index = index; root.nav(root.waiting ? "back" : "accept") }
                    }
                }
            }
        }
    }
}
