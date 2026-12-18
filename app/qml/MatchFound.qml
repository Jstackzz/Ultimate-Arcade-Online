import QtQuick

// MATCH FOUND, over whatever screen the player is on while a Ranked or Kasual search runs. A (or a click on ACCEPT)
// accepts, and the time to answer runs down; with Settings, Accept matches automatically (off by default) the match is
// accepted as it is found, and this shows who it is against and that it connects. Declining keeps the two players apart for a
// while, so it is never one press: B is held for a second (the bar fills), and A never declines. A decline keeps
// searching (online.declineAndSearchOn).
Item {
    id: root
    anchors.fill: parent
    visible: online.phase === "found" || (online.phase === "connecting" && online.autoAccepted)
    readonly property bool auto: online.autoAccepted
    readonly property var found: online.found
    readonly property var opponent: found.opponent || ({})
    readonly property int holdMs: 1000
    property bool holding: false
    property real hold: 0       // 0 to 1: B held, towards the decline
    onVisibleChanged: endHold()

    function beginHold() { holding = true; holdAnim.restart() }
    function endHold() {
        holding = false
        holdAnim.stop()
        hold = 0
    }
    function nav(a) {
        if (a === "back") {
            // a key held before this came up (the search's B) or repeating is not a new press
            if (!holding && !input.backRepeat()) beginHold()
        } else if (!auto && (a === "accept" || a === "start")) {
            online.accept()
        }
    }
    function released(a) { if (a === "back") endHold() }
    NumberAnimation {
        id: holdAnim
        target: root
        property: "hold"
        from: 0
        to: 1
        duration: root.holdMs
        onFinished: {
            root.endHold()
            online.declineAndSearchOn()  // the search goes on: only CANCEL SEARCH ends it
        }
    }

    Rectangle { anchors.fill: parent; color: "#d8000000" }
    MouseBack { modal: true }  // a right click is B: the same hold to decline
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
            spacing: Theme.px(18)
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: ((root.found.ranked ? "RANKED" : "KASUAL") + "  ·  " +
                       ((library.game(root.found.game || "") || {}).title || "")).toUpperCase()
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(22)
                font.weight: Font.Bold
                font.letterSpacing: Theme.px(4)
            }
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
                visible: text !== ""
                text: {
                    const c = root.found.connection || {}
                    const parts = []
                    if (root.opponent.title) parts.push(root.opponent.title.toUpperCase())
                    if (c.estimate !== undefined && c.estimate !== null) parts.push("PING ABOUT " + c.estimate + " MS")
                    else if (c.ping !== undefined && c.ping !== null) parts.push("THEIR PING " + c.ping + " MS")
                    return parts.join("   ·   ")
                }
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(20)
                font.weight: Font.DemiBold
                font.letterSpacing: Theme.px(2)
            }
            Item { width: 1; height: Theme.px(6) }
            // accepted for the player: nothing to press; else A accepts, and the time runs down
            ModeButton {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: !root.auto
                label: "ACCEPT"
                current: true
                onClicked: root.nav("accept")
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: root.auto ? "CONNECTING..." : online.acceptSeconds + " S"
                color: !root.auto && online.acceptSeconds <= 5 ? Theme.bad : Theme.gold
                font.family: Theme.font
                font.pixelSize: Theme.px(26)
                font.weight: Font.Bold
                font.letterSpacing: Theme.px(2)
            }
            // declining: B held, or the mouse pressed and held here (the same bar), the bar fills
            Item {
                anchors.horizontalCenter: parent.horizontalCenter
                width: declineCol.width
                height: declineCol.height
                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -Theme.px(14)
                    cursorShape: Qt.PointingHandCursor
                    onPressed: if (!root.holding) root.beginHold()
                    onReleased: root.endHold()
                    onCanceled: root.endHold()
                    onExited: if (pressed) root.endHold()
                }
                Column {
                    id: declineCol
                    spacing: Theme.px(8)
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: root.holding ? "DECLINING..." : "HOLD B, OR HOLD THE MOUSE HERE, TO DECLINE"
                        color: root.holding ? Theme.bad : Theme.faint
                        font.family: Theme.font
                        font.pixelSize: Theme.px(18)
                        font.weight: Font.DemiBold
                        font.letterSpacing: Theme.px(2)
                    }
                    Rectangle {
                        width: Theme.px(300)
                        height: Theme.px(8)
                        radius: height / 2
                        color: "#1a1412"
                        border.color: Theme.line
                        border.width: 1
                        Rectangle {
                            width: parent.width * root.hold
                            height: parent.height
                            radius: parent.radius
                            color: Theme.bad
                        }
                    }
                }
            }
        }
    }
}
