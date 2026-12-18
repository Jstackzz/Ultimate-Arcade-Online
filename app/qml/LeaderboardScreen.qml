import QtQuick
import QtQuick.Controls

// The leaderboard of one game: RANKED (rank, player, rank badge, Elo and sets won and lost) and, on a server that has
// King of the Hill, RESPECT (rank, player, rank badge, the Respect Points spectators gave and how many ratings that
// is); LB and RB switch. Your own row stands out, and shows at the bottom when you are further down.
Item {
    id: root
    property var app
    property var game: ({})
    property int first: 0   // the first row shown
    property string by: "elo"   // the tab shown: "elo" (RANKED) or "respect"
    readonly property bool hasRespect: online.serverHas("koth")
    // only the answer to the tab shown counts: a slow one for the other tab must not fill this one's rows
    readonly property bool current: online.board.game === root.game.id && (online.board.by || "elo") === root.by
    readonly property var rows: current ? (online.board.rows || []) : []
    readonly property var me: current ? online.board.me : undefined
    readonly property int visibleRows: 10
    readonly property var prompts: hasRespect
        ? [{action: "tabLeft", text: "Ranked"}, {action: "tabRight", text: "Respect"}, {action: "dpad", text: "Scroll"},
           {action: "option", text: "Refresh"}, {action: "back", text: "Back"}]
        : [{action: "dpad", text: "Scroll"}, {action: "option", text: "Refresh"}, {action: "back", text: "Back"}]

    Component.onCompleted: online.loadBoard(root.game.id, root.by)

    function show(which) {
        if (!hasRespect || which === by) return
        by = which
        first = 0
        online.loadBoard(root.game.id, root.by)
    }
    function nav(a) {
        if (a === "tabLeft") show("elo")
        else if (a === "tabRight") show("respect")
        else if (a === "up") first = Math.max(0, first - 1)
        else if (a === "down") first = Math.max(0, Math.min(rows.length - visibleRows, first + 1))
        else if (a === "option") online.loadBoard(root.game.id, root.by)
        else if (a === "back") app.pop()
    }

    Column {
        anchors.left: parent.left
        anchors.leftMargin: Theme.px(96)
        anchors.top: parent.top
        anchors.topMargin: Theme.px(70)
        spacing: Theme.px(6)
        Text {
            text: (root.game.title || "").toUpperCase() + (root.by === "respect" ? "  ·  RESPECT" : "  ·  RANKED")
            color: Theme.dim
            font.family: Theme.font
            font.pixelSize: Theme.px(22)
            font.weight: Font.Bold
            font.letterSpacing: Theme.px(4)
        }
        GoldText {
            text: "LEADERBOARD"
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

    component Cell: Text {
        property bool head: false
        required property int cellWidth
        width: Theme.px(cellWidth)
        elide: Text.ElideRight
        anchors.verticalCenter: parent.verticalCenter
        color: head ? Theme.dim : Theme.text
        font.family: Theme.font
        font.pixelSize: head ? Theme.px(18) : Theme.px(23)
        font.weight: head ? Font.Bold : Font.DemiBold
        font.letterSpacing: Theme.px(2)
    }

    component BoardRow: Rectangle {
        property var entry: ({})
        property bool mine: false
        property bool header: false
        width: Theme.px(1240)
        height: Theme.px(56)
        radius: Theme.px(6)
        color: header ? "transparent" : mine ? "#2a1714" : "#1a1412"
        border.color: mine ? Theme.gold : "transparent"
        border.width: Theme.px(2)
        Row {
            anchors.left: parent.left
            anchors.leftMargin: Theme.px(24)
            anchors.verticalCenter: parent.verticalCenter
            Cell { head: header; cellWidth: 110; text: header ? "RANK" : "#" + entry.rank }
            Cell { head: header; cellWidth: 420; text: header ? "PLAYER" : String(entry.name || online.account).toUpperCase() }
            Item {  // the rank badge (its name where there is no picture)
                width: Theme.px(280)
                height: parent.height
                Text {
                    visible: header
                    anchors.verticalCenter: parent.verticalCenter
                    text: "TITLE"
                    color: Theme.dim
                    font.family: Theme.font
                    font.pixelSize: Theme.px(18)
                    font.weight: Font.Bold
                    font.letterSpacing: Theme.px(2)
                }
                RankBadge {
                    anchors.verticalCenter: parent.verticalCenter
                    title: header ? "" : entry.title
                    h: Theme.px(44)
                }
            }
            Cell { head: header; cellWidth: 180; text: header ? (root.by === "respect" ? "RESPECT" : "ELO")
                                                              : String(root.by === "respect" ? entry.respect : entry.elo) }
            Cell { head: header; cellWidth: 200; text: header ? (root.by === "respect" ? "RATINGS" : "SETS W–L")
                                                              : root.by === "respect" ? String(entry.ratings)
                                                                                      : entry.wins + " – " + entry.losses }
        }
    }

    // the two boards (LB, RB), where the server has King of the Hill's Respect Points
    Row {
        visible: root.hasRespect
        anchors.left: parent.left
        anchors.leftMargin: Theme.px(96)
        anchors.top: parent.top
        anchors.topMargin: Theme.px(206)
        spacing: Theme.px(14)
        Repeater {
            model: [{id: "elo", label: "RANKED"}, {id: "respect", label: "RESPECT"}]
            Rectangle {
                required property var modelData
                readonly property bool on: root.by === modelData.id
                width: tabLabel.implicitWidth + Theme.px(48)
                height: Theme.px(44)
                radius: height / 2
                color: on ? "#2a1714" : "transparent"
                border.color: on ? Theme.gold : Theme.line
                border.width: Theme.px(2)
                Text {
                    id: tabLabel
                    anchors.centerIn: parent
                    text: modelData.label
                    color: parent.on ? Theme.goldLight : Theme.dim
                    font.family: Theme.font
                    font.pixelSize: Theme.px(20)
                    font.weight: Font.Bold
                    font.letterSpacing: Theme.px(3)
                }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.show(parent.modelData.id) }
            }
        }
    }

    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: Theme.px(260)
        spacing: Theme.px(8)
        BoardRow { header: true }
        Repeater {
            model: root.rows.slice(root.first, root.first + root.visibleRows)
            BoardRow {
                required property var modelData
                entry: modelData
                mine: modelData.name === online.account
            }
        }
        Text {
            visible: root.rows.length === 0
            topPadding: Theme.px(30)
            text: !root.current ? "LOADING..." : root.by === "respect" ? "NOBODY HAS RESPECT POINTS IN THIS GAME YET"
                                                                       : "NOBODY HAS PLAYED RANKED IN THIS GAME YET"
            color: Theme.dim
            font.family: Theme.font
            font.pixelSize: Theme.px(24)
            font.weight: Font.Bold
            font.letterSpacing: Theme.px(2)
        }
        Item { width: 1; height: Theme.px(14); visible: root.me !== undefined }
        BoardRow {
            visible: root.me !== undefined && root.rows.slice(root.first, root.first + root.visibleRows)
                                                  .every(r => r.name !== online.account)
            entry: root.me || ({})
            mine: true
        }
    }
}
