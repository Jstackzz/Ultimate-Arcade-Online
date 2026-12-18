import QtQuick

// OPPONENT FOUND: Project 3DO's accept screen (its recomp/common/src/mk3d/online.cpp, OverPractice and Announce) for
// this app, drawn over whatever the player is on: a menu in the launcher, or the game's window (Training while the
// search waits, which pauses under it). One instance in each program's window (Main.qml, SearchOverlay.qml); the stage
// says which one shows, and only the window in front gets the buttons.
//
//   found      OPPONENT FOUND, the rank badge, the name (Ranked: not yet), the ping, ACCEPT / DECLINE, the time left
//   accepted   OPPONENT, WAITING FOR THEM TO ACCEPT, and CANCEL
//   connecting OPPONENT with their name, CONNECTING; then STARTING. Nothing to press
//
// stage comes from the hub ("" hides it). Nothing is answered in the first moments, nor while a button that was
// pressed before the card came up is still held (QuietStart.qml). Left and right choose, A answers; B held for a second
// (or the right mouse button) declines too: a decline keeps the two players apart for a while, so it is never one tap.
// Declining and cancelling after an accept both keep the search going (online.declineAndSearchOn).
Item {
    id: root
    anchors.fill: parent
    property string stage: ""            // "", "found", "accepted", "connecting", "starting"
    property var found: ({})             // the server's match_found, its opponent filled in by match_peer
    property string gameTitle: ""
    property int secondsLeft: 20
    property int secondsTotal: 20        // match_found's accept_timeout: only a fallback is a number of our own
    property var held: () => false       // a button or key is down (InputHub.anyHeld)
    signal accepted()
    signal declined()                    // DECLINE, B held, or CANCEL after ACCEPT: the search goes on

    readonly property bool asking: stage === "found"
    readonly property var opponent: found.opponent || ({})
    readonly property string rank: opponent.title || found.opponent_title || ""   // Ranked sends only opponent_title
    readonly property var connection: found.connection || ({})
    readonly property int holdMs: 1000
    property int index: 0
    property bool answered: false
    property bool holding: false
    property real hold: 0                // 0 to 1: B held, towards the decline
    visible: stage !== ""

    QuietStart {
        id: quiet
        active: root.asking
        held: root.held
    }
    readonly property bool quietNow: quiet.quiet

    // a second press of the A that accepted must not be the CANCEL that comes up in its place
    property double cancelFrom: 0
    onStageChanged: if (stage === "accepted") cancelFrom = Date.now() + 1000
    onAskingChanged: {
        endHold()
        if (!asking) return
        index = 0                        // ACCEPT is chosen, as in 3DO
        answered = false
    }
    onVisibleChanged: endHold()

    function beginHold() { holding = true; holdAnim.restart() }
    function endHold() {
        holding = false
        holdAnim.stop()
        hold = 0
    }
    function nav(a) {
        if (stage === "accepted") {
            if (Date.now() >= cancelFrom && (a === "accept" || a === "start" || a === "back")) declined()
            return
        }
        if (!asking || quietNow || answered) return
        if (a === "left" || a === "right" || a === "up" || a === "down") index = 1 - index
        // a B still held from before (a key repeating) is not a new press
        else if (a === "back") { if (!holding && !input.backRepeat()) beginHold() }
        else if (a === "accept" || a === "start") answer(index)
    }
    function released(a) { if (a === "back") endHold() }
    function answer(which) {
        answered = true                  // one answer a match, whatever is pressed next
        if (which === 0) accepted()
        else declined()
    }
    Connections {
        target: input
        function onNavReleased(a) { root.released(a) }
    }
    NumberAnimation {
        id: holdAnim
        target: root
        property: "hold"
        from: 0
        to: 1
        duration: root.holdMs
        onFinished: {
            root.endHold()
            if (root.asking && !root.answered) root.answer(1)
        }
    }

    Rectangle { anchors.fill: parent; color: "#aa000000" }                  // the fight or the menu, dimmed behind it
    MouseBack { modal: true }                                               // a right click is B: the same hold

    Rectangle {
        anchors.centerIn: parent
        width: Theme.px(860)
        height: col.implicitHeight + Theme.px(72)
        radius: Theme.px(14)
        color: Theme.panel
        border.color: Theme.gold
        border.width: Theme.px(3)

        Column {
            id: col
            anchors.centerIn: parent
            width: parent.width - Theme.px(80)
            spacing: Theme.px(16)

            component Line: Text {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: text !== ""
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(20)
                font.weight: Font.Bold
                font.letterSpacing: Theme.px(2)
            }
            Line {
                text: ((root.found.ranked ? "RANKED" : "KASUAL") + "  ·  " + root.gameTitle).toUpperCase()
                font.pixelSize: Theme.px(22)
                font.letterSpacing: Theme.px(4)
            }
            GoldText {
                anchors.horizontalCenter: parent.horizontalCenter
                text: root.asking ? "OPPONENT FOUND" : "OPPONENT"
                pixelSize: Theme.px(68)
                weight: Font.Black
                spacing: Theme.px(5)
            }
            RankBadge {                                                      // the rank badge, its own shape kept
                anchors.horizontalCenter: parent.horizontalCenter
                title: root.rank
                h: Theme.px(120)
            }
            Line {
                text: root.opponent.name ? root.opponent.name.toUpperCase()
                                         : "NAME SHOWS ONCE YOU BOTH ACCEPT"
                color: root.opponent.name ? Theme.text : Theme.faint
                font.pixelSize: root.opponent.name ? Theme.px(34) : Theme.px(18)
            }
            Line {
                text: {
                    const c = root.connection, parts = []
                    if (c.estimate !== undefined && c.estimate !== null) parts.push("PING ABOUT " + c.estimate + " MS")
                    else if (c.ping !== undefined && c.ping !== null) parts.push("THEIR PING " + c.ping + " MS")
                    if (c.link === "wifi") parts.push("WI-FI")
                    else if (c.link === "ethernet") parts.push("WIRED")
                    return parts.join("   ·   ")
                }
            }
            Item { width: 1; height: Theme.px(2) }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: root.asking
                spacing: Theme.px(28)
                opacity: root.quietNow ? 0.45 : 1                            // dimmed until it takes an answer
                Behavior on opacity { NumberAnimation { duration: 160 } }
                ModeButton {
                    label: "ACCEPT"
                    width: Theme.px(250)
                    current: root.index === 0
                    onHovered: root.index = 0
                    onClicked: { root.index = 0; root.nav("accept") }
                }
                ModeButton {
                    label: "DECLINE"
                    width: Theme.px(250)
                    current: root.index === 1
                    onHovered: root.index = 1
                    onClicked: { root.index = 1; root.nav("accept") }
                }
            }
            Line {
                text: root.asking ? "ACCEPT IN " + root.secondsLeft
                    : root.stage === "accepted" ? "WAITING FOR THEM TO ACCEPT"
                    : root.stage === "connecting" ? "CONNECTING..." : root.stage === "starting" ? "STARTING..." : ""
                color: root.asking && root.secondsLeft <= 5 ? Theme.bad : Theme.gold
                font.pixelSize: Theme.px(26)
            }
            Rectangle {                                                      // the time left, as a bar
                anchors.horizontalCenter: parent.horizontalCenter
                visible: root.asking
                width: Theme.px(528)
                height: Theme.px(8)
                radius: height / 2
                color: "#1a1412"
                border.color: Theme.line
                Rectangle {
                    width: parent.width * Math.max(0, Math.min(1, root.secondsLeft / Math.max(1, root.secondsTotal)))
                    height: parent.height
                    radius: parent.radius
                    color: root.secondsLeft <= 5 ? Theme.bad : Theme.gold
                    Behavior on width { NumberAnimation { duration: 1000 } }
                }
            }
            // B held declines too: the bar fills
            Column {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: root.asking
                spacing: Theme.px(6)
                Line {
                    text: root.holding ? "DECLINING..." : "HOLD B TO DECLINE  ·  YOUR SEARCH GOES ON"
                    color: root.holding ? Theme.bad : Theme.faint
                    font.pixelSize: Theme.px(16)
                    font.weight: Font.DemiBold
                }
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Theme.px(300)
                    height: Theme.px(6)
                    radius: height / 2
                    color: "#1a1412"
                    border.color: Theme.line
                    Rectangle {
                        width: parent.width * root.hold
                        height: parent.height
                        radius: parent.radius
                        color: Theme.bad
                    }
                }
            }
            ModeButton {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: root.stage === "accepted"
                label: "CANCEL"
                current: true
                onClicked: root.nav("accept")
            }
        }
    }
}
