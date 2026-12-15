import QtQuick

// One match of a bracket (TournamentHub's `rounds`): its two players on two lines, who won gold, the score at the end of
// each line; before it is played its ready state and countdown; the player's own match lit.
Item {
    id: root
    property var m: ({})
    readonly property bool done: m.state === "done"
    readonly property bool live: m.state === "playing"
    readonly property bool waitingReady: m.state === "ready"
    readonly property bool starting: waitingReady && online.tournaments.secondsLeft(m.startsUntil || 0) >= 0
    readonly property real rowH: height / 2
    readonly property real fontPx: Math.max(Theme.px(13), Math.min(Theme.px(24), rowH * 0.58))

    function side(a) {  // what one line shows: its name, how it stands, its right-hand text
        const name = a ? m.aText : m.bText
        const bye = a ? m.aBye : m.bBye
        const who = a ? m.a : m.b
        const won = done && m.winner !== "" && who === m.winner
        const lost = done && !won && !bye && who !== ""
        const forfeited = lost && m.how === "forfeit"
        let right = ""
        let rightColor = Theme.dim
        if (done && m.how === "played") {
            right = String(a ? m.scoreA : m.scoreB)
            rightColor = won ? Theme.goldLight : Theme.faint
        } else if (forfeited) {
            right = "FF"
            rightColor = Theme.bad
        } else if (a && live) {
            right = "LIVE"
            rightColor = Theme.bad
        } else if (a && starting) {
            right = "GO"
            rightColor = Theme.good
        } else if (a && waitingReady) {
            const s = online.tournaments.secondsLeft(m.readyUntil || 0)
            right = s >= 0 ? String(s) : ""
            rightColor = Theme.gold
        }
        const color = bye ? Theme.faint : won ? Theme.goldLight : lost ? Theme.faint
                    : name === "..." ? Theme.faint : root.live ? "white" : Theme.text
        return {name: name, color: color, bold: won || (!done && name !== "..." && !bye),
                right: right, rightColor: rightColor,
                ready: waitingReady && (a ? m.readyA : m.readyB)}
    }
    // reading the ticks makes the countdowns count
    readonly property int tick: online.tournaments.ticks
    readonly property var lineA: { tick; return side(true) }
    readonly property var lineB: { tick; return side(false) }

    Rectangle {
        anchors.fill: parent
        radius: Theme.px(7)
        color: m.mine ? "#2a1714" : "#1a1412"
        border.color: m.mine ? Theme.gold : root.live ? Theme.red : root.waitingReady ? Theme.goldDeep : Theme.line
        border.width: m.mine ? Theme.px(3) : Theme.px(1.5)
    }
    Rectangle {  // a glow behind the player's own match
        visible: m.mine === true
        anchors.fill: parent
        anchors.margins: -Theme.px(5)
        z: -1
        radius: Theme.px(11)
        color: "transparent"
        border.color: Theme.gold
        border.width: Theme.px(2)
        opacity: 0.35
    }
    Rectangle {  // the line between the two players
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.margins: Theme.px(2)
        height: Theme.px(1)
        color: Theme.line
    }

    component Line: Item {
        id: ln
        property var info
        property real topY
        property real fontPx
        x: 0
        y: topY
        width: parent.width
        height: parent.height / 2
        Rectangle {  // ready: a small light before the name
            visible: ln.info.ready
            width: Theme.px(8)
            height: Theme.px(8)
            radius: width / 2
            color: Theme.good
            anchors.left: parent.left
            anchors.leftMargin: Theme.px(8)
            anchors.verticalCenter: parent.verticalCenter
        }
        Text {
            id: nm
            anchors.left: parent.left
            anchors.leftMargin: Theme.px(ln.info.ready ? 22 : 12)
            anchors.right: rt.left
            anchors.rightMargin: Theme.px(6)
            anchors.verticalCenter: parent.verticalCenter
            text: ln.info.name.toUpperCase()
            elide: Text.ElideRight
            color: ln.info.color
            font.family: Theme.font
            font.pixelSize: ln.fontPx
            font.weight: ln.info.bold ? Font.Bold : Font.DemiBold
            font.letterSpacing: Theme.px(1)
        }
        Text {
            id: rt
            anchors.right: parent.right
            anchors.rightMargin: Theme.px(12)
            anchors.verticalCenter: parent.verticalCenter
            text: ln.info.right
            color: ln.info.rightColor
            font.family: Theme.font
            font.pixelSize: ln.info.right.length > 1 ? ln.fontPx * 0.8 : ln.fontPx
            font.weight: Font.Black
            font.letterSpacing: Theme.px(1)
        }
    }
    Line { info: root.lineA; topY: 0; fontPx: root.fontPx }
    Line { info: root.lineB; topY: root.rowH; fontPx: root.fontPx }
}
