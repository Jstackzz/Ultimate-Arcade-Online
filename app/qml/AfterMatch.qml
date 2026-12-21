import QtQuick

// The screen between the matches of a series, and after it: the score, REMATCH and LEAVE for a Kasual series (a ranked
// set's next match starts by itself: LEAVE SET), the seconds left, the set's outcome and the Elo it moved. Both programs
// show it, as the state is the same in both (online, the hub's or its mirror): the launcher's MatchScreen has it in its
// panel (with the search that opens it), and the game's window shows it in place of the match, so no window closes and
// opens between two matches (GameMain.qml, compact).
//
// A ranked set left after a match counted is lost: LEAVE SET and BACK ask first. LEAVE (and LEAVE SET) end the series
// and the search it came from goes on (online.willSearchOn); BACK ends it and nothing searches afterwards.
//
// A private match's series (series.lobby: the room's code, 1.10.4) is a Kasual one, with no search after it: LEAVE and
// BACK take the player out of the room, the screen goes (in the game's window, which closes: the launcher's room screen
// is under it), and so does it once the series is over (the other left: the player stays in the room, as its host).
Item {
    id: root
    width: Theme.px(1200)
    height: Theme.px(560)
    property var game: ({})                  // the game: its id and title
    property bool ranked: false              // the search this screen opened (SEARCH AGAIN goes on with the same)
    property bool compact: false             // in the game's window: no search of its own, its game named at the top
    property var counts: ({})                // online.gameCounts: how many search this game (launcher only)
    signal closeRequested()                  // BACK: this screen is left (the launcher goes back, the window closes)
    signal searchAgain()                     // SEARCH AGAIN (launcher only)

    readonly property string phase: online.phase
    readonly property var series: online.series
    readonly property var result: online.result
    readonly property bool seriesOn: series.state === "between" || series.state === "playing"
    readonly property bool seriesOver: series.state === "over"
    readonly property bool searching: phase === "searching"
    readonly property bool busy: ["found", "connecting", "starting", "playing", "reporting", "finishing"].indexOf(phase) >= 0
    // the search waits for the sign-in to the server (it came back a moment ago, or is on its way): it starts by itself
    readonly property bool signingIn: !compact && online.searchWaiting && !searching && !busy
    readonly property bool waiting: searching || busy || signingIn
    readonly property bool betweenRanked: series.state === "between" && !!series.ranked
    readonly property bool room: !!series.lobby   // a private match's series
    // asking before a ranked set is left ("how": the way out it was asked for, BACK or LEAVE SET)
    property bool confirming: false
    property string how: ""
    readonly property var buttons: confirming ? ["LEAVE THE SET", "STAY"]
                                 : seriesOn ? (series.ranked ? ["LEAVE SET"] : ["REMATCH", "LEAVE"])
                                 : waiting ? ["CANCEL"]
                                 : compact ? ["BACK"] : ["SEARCH AGAIN", "BACK"]
    property int index: 0
    // back to the first button when the set of buttons changes, not each time the hub re-reads the series (every second
    // while a rematch is offered: the chosen LEAVE would jump back to REMATCH)
    readonly property string buttonSet: buttons.join("|")
    onButtonSetChanged: index = 0
    // the prompts the launcher's bar shows
    readonly property var prompts: waiting ? [{action: "back", text: "Cancel"}]
                                 : [{action: "accept", text: "Select"}, {action: "back", text: "Back"}]

    // presses in the first moments of a search are ignored: a double press of the button that started it must not
    // cancel it (and a cancelled search is another to start, and another wait)
    readonly property int guardMs: 750
    property double guardUntil: 0
    function guard() { guardUntil = Date.now() + guardMs }
    onSearchingChanged: if (searching) guard()

    SeriesText { id: words; series: root.series; account: online.account }
    // a private match's series is over (the other left, or nobody asked for a rematch in time): the outcome shows a moment,
    // then the window goes and the room is under it
    onSeriesOverChanged: if (seriesOver && room && compact) overTimer.restart()
    Timer { id: overTimer; interval: 3500; onTriggered: root.leave() }
    // the rank change stays up for a while: the search after a set (Settings, Search again) is on at once, and its
    // screen would otherwise hide it
    property bool rankShown: false
    onRankChangedChanged: {
        rankShown = words.rankChanged
        if (words.rankChanged) rankTimer.restart()
    }
    Timer { id: rankTimer; interval: 25000; onTriggered: root.rankShown = false }
    readonly property bool rankChanged: words.rankChanged

    function choose(label) {
        if (label === "REMATCH") online.rematch()
        else if (label === "LEAVE") {
            online.leaveSeries(true)                   // the set ends, the search goes on (a room: the player leaves it)
            if (room) { online.clearResult(); closeRequested() }
        }
        else if (label === "LEAVE SET") { how = "set"; confirming = true; index = 0 }
        else if (label === "LEAVE THE SET") {
            confirming = false
            if (how === "back") leave()
            else online.leaveSeries(true)
        }
        else if (label === "STAY") confirming = false
        else if (label === "CANCEL") online.cancelSearch()
        else if (label === "SEARCH AGAIN") {
            guard()
            online.clearResult()
            searchAgain()
        }
        else if (label === "BACK") leave()
    }
    // out of the screen: the series ends and nothing searches
    function leave() {
        if (searching || busy || signingIn) online.cancelSearch()
        online.leaveSeries(false)
        online.clearResult()
        closeRequested()
    }
    // B (and the window's X): a ranked set asks first
    function back() {
        if (confirming) { confirming = false; return }
        if (betweenRanked) { how = "back"; confirming = true; index = 1; return }  // STAY is chosen
        leave()
    }
    function nav(a) {
        if (Date.now() < guardUntil) return
        if (waiting && a !== "back") return  // A, start and the rest do nothing while it searches
        index = Math.min(index, buttons.length - 1)
        if (a === "left") index = (index + buttons.length - 1) % buttons.length
        else if (a === "right") index = (index + 1) % buttons.length
        else if (a === "back") back()
        else if (a === "accept" || a === "start") choose(buttons[index])
    }

    Rectangle {
        anchors.fill: parent
        radius: Theme.px(14)
        color: "#e0110d0c"
        border.color: Theme.line
        border.width: Theme.px(2)

        Column {
            anchors.centerIn: parent
            width: parent.width - Theme.px(100)
            spacing: Theme.px(20)

            Text {  // in the game's window: which game and set
                visible: root.compact
                anchors.horizontalCenter: parent.horizontalCenter
                text: ((root.room ? "PRIVATE MATCH" : root.series.ranked ? "RANKED" : "KASUAL") + "  ·  " +
                       (root.game.title || "")).toUpperCase()
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(22)
                font.weight: Font.Bold
                font.letterSpacing: Theme.px(4)
            }
            // what is going on, in big letters
            GoldText {
                anchors.horizontalCenter: parent.horizontalCenter
                text: root.confirming ? "LEAVE THE SET?"
                    : root.searching || root.signingIn ? "SEARCHING"
                    : root.phase === "connecting" || root.phase === "starting" ? "CONNECTING"
                    : root.phase === "reporting" || root.phase === "finishing" ? "MATCH OVER"
                    : root.seriesOver ? words.outcomeText
                    : root.seriesOn ? (root.result.you_won === true ? "YOU WIN" : root.result.you_won === false ? "YOU LOSE"
                                       : root.result.drawn === true ? "DRAW" : "NEXT MATCH")
                    : root.result.you_won === true ? "YOU WIN" : root.result.you_won === false ? "YOU LOSE"
                    : root.result.drawn === true ? "DRAW"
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
                    if (root.confirming) return "A RANKED SET LEFT AFTER A MATCH COUNTS AS A LOSS"
                    if (root.searching) {
                        const s = online.searchSeconds
                        const c = root.counts[root.game.id] || {}
                        return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0") +
                               (root.compact ? "" : "   ·   " + (c.searching || 0) + " SEARCHING THIS GAME")
                    }
                    if (root.busy) return online.phaseText.toUpperCase()
                    if (root.signingIn) return "SIGNING IN TO THE SERVER..."
                    if (root.seriesOver) return words.eloText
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
                    if (root.confirming) return ""
                    if (root.seriesOn && root.series.state === "between") {
                        const t = online.seriesSeconds
                        if (root.series.ranked) return "THE NEXT MATCH STARTS ONCE YOU BOTH ARE BACK  ·  " + t + " S"
                        if (root.series.you_ready) return "WAITING FOR " + (root.series.opponent || "THEM").toUpperCase() + "  ·  " + t + " S"
                        if (root.series.them_ready) return (root.series.opponent || "THEY").toUpperCase() + " WANTS A REMATCH  ·  " + t + " S"
                        return "REMATCH?  ·  " + t + " S"
                    }
                    if (root.searching && root.seriesOver && root.rankShown) return words.outcomeText + "   ·   " + words.eloText
                    if (root.searching && root.ranked) return "RANKED: YOU MEET PLAYERS NEAR YOUR ELO FIRST, THEN ANYONE"
                    if (root.signingIn) return "YOUR SEARCH STARTS AS SOON AS YOU ARE SIGNED IN"
                    if (root.seriesOver || (!root.busy && !root.searching))
                        return root.compact ? "BACK TO THE MENU" : "SEARCH AGAIN, OR GO BACK TO THE ONLINE MENU"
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
                    visible: root.seriesOn && !root.waiting && !root.confirming && !!root.series.opponent_title &&
                             !(root.rankChanged && root.rankShown)
                    title: root.series.opponent_title
                    h: Theme.px(60)
                }
                Row {
                    anchors.centerIn: parent
                    visible: root.rankChanged && root.rankShown
                    spacing: Theme.px(30)
                    RankBadge { anchors.verticalCenter: parent.verticalCenter; title: words.myElo ? words.myElo.title_before : ""; h: Theme.px(60) }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: words.rankUp ? "RANK UP  ▶" : "RANK DOWN  ▶"
                        color: words.rankUp ? Theme.good : Theme.bad
                        font.family: Theme.font
                        font.pixelSize: Theme.px(36)
                        font.weight: Font.Black
                        font.letterSpacing: Theme.px(4)
                    }
                    RankBadge { anchors.verticalCenter: parent.verticalCenter; title: words.myElo ? words.myElo.title_after : ""; h: Theme.px(60) }
                }
                Row {
                    anchors.centerIn: parent
                    spacing: Theme.px(18)
                    visible: root.waiting && !(root.rankChanged && root.rankShown)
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
                                running: root.waiting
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
