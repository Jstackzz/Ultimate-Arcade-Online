import QtQuick
import QtQuick.Controls

// The ranked leaderboard of one game: rank, player, rank badge, Elo and sets won and lost; your own row stands out,
// and shows at the bottom when you are further down.
Item {
    id: root
    property var app
    property var game: ({})
    property int first: 0   // the first row shown
    readonly property var rows: online.board.game === root.game.id ? (online.board.rows || []) : []
    readonly property var me: online.board.game === root.game.id ? online.board.me : undefined
    readonly property int visibleRows: 10
    readonly property var prompts: [{action: "dpad", text: "Scroll"}, {action: "option", text: "Refresh"},
                                    {action: "back", text: "Back"}]

    Component.onCompleted: online.loadBoard(root.game.id)

    function nav(a) {
        if (a === "up") first = Math.max(0, first - 1)
        else if (a === "down") first = Math.max(0, Math.min(rows.length - visibleRows, first + 1))
        else if (a === "option") online.loadBoard(root.game.id)
        else if (a === "back") app.pop()
    }

    Column {
        anchors.left: parent.left
        anchors.leftMargin: Theme.px(96)
        anchors.top: parent.top
        anchors.topMargin: Theme.px(70)
        spacing: Theme.px(6)
        Text {
            text: (root.game.title || "").toUpperCase() + "  ·  RANKED"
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
            Cell { head: header; cellWidth: 180; text: header ? "ELO" : String(entry.elo) }
            Cell { head: header; cellWidth: 200; text: header ? "SETS W–L" : entry.wins + " – " + entry.losses }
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
            text: online.board.game === root.game.id ? "NOBODY HAS PLAYED RANKED IN THIS GAME YET" : "LOADING..."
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
