import QtQuick

// One line of a settings page. kind: "choice" (left and right go through values), "slider" (0 to 100), "text"
// (A opens the on-screen keyboard), "action" (A does it), "info" (only shows), "binding" (a game action with the
// controller buttons and keys that press it; A remaps).
Item {
    id: root
    property string label
    property string kind: "choice"
    property var values: []        // choice: display texts
    property int choice: 0         // choice: the shown one
    property int amount: 0         // slider
    property string value          // text, info
    property var badge: ""         // a rank's title: its badge after the label
    property bool current: false
    property bool compact: false   // a shorter line
    // binding: the labels of its controller buttons and keys, whether this player has a keyboard, and while a press
    // is waited for, waiting and what to say
    property var padChips: []
    property var keyChips: []
    property bool hasKeys: true
    property bool waiting: false
    property string waitText: ""
    signal changed(int delta)
    signal activated()
    signal hovered()    // the mouse moved over the line: the screen makes it the current one
    signal clicked()    // a left click on it: the screen does what A does on it (its arrows and slider act at once)

    width: parent ? parent.width : Theme.px(1100)
    height: Theme.px(compact ? 58 : 70)

    Rectangle {
        anchors.fill: parent
        radius: Theme.px(6)
        color: root.current ? "#2a1714" : "transparent"
        border.color: root.current ? Theme.gold : "transparent"
        border.width: Theme.px(2)
    }
    Hit {
        anchors.fill: parent
        onMoved: root.hovered()
        onClicked: root.clicked()
    }
    RankBadge {
        anchors.left: labelText.right
        anchors.leftMargin: Theme.px(24)
        anchors.verticalCenter: parent.verticalCenter
        title: root.badge
        h: root.height - Theme.px(16)
    }
    Text {
        id: labelText
        anchors.left: parent.left
        anchors.leftMargin: Theme.px(26)
        anchors.verticalCenter: parent.verticalCenter
        text: root.label.toUpperCase()
        color: root.current ? "white" : Theme.text
        font.family: Theme.font
        font.pixelSize: Theme.px(23)
        font.weight: Font.DemiBold
        font.letterSpacing: Theme.px(2)
    }
    // a controller button as the player's controller labels it (a letter or symbol in a circle for the face buttons, a
    // box for the rest), in the colours of the prompts bar
    component Chip: Rectangle {
        id: chip
        property string label
        readonly property color tint: ({"A": "#6abf3c", "B": "#d8433a", "X": "#3b82d8", "Y": "#e0b62e",
                                        "\u2715": "#7fa6e8", "\u25CB": "#e0625a", "\u25A1": "#d77bc4",
                                        "\u25B3": "#4fc39a"})[label] || "#8d8378"
        width: Math.max(height, chipText.implicitWidth + Theme.px(20))
        height: Theme.px(36)
        radius: label.length === 1 ? height / 2 : Theme.px(7)
        color: "#0c0a09"
        border.color: tint
        border.width: Theme.px(2)
        Text {
            id: chipText
            anchors.centerIn: parent
            text: chip.label
            color: chip.tint
            font.family: Theme.font
            font.weight: Font.Bold
            font.pixelSize: Theme.px(chip.label.length === 1 ? 20 : 17)
        }
    }

    // binding: the controller's buttons, then the keyboard's keys, in columns (SettingsScreen's header has the same)
    Row {
        visible: root.kind === "binding" && !root.waiting
        anchors.right: parent.right
        anchors.rightMargin: Theme.px(26)
        anchors.verticalCenter: parent.verticalCenter
        spacing: Theme.px(20)
        Row {
            width: Theme.px(520)
            spacing: Theme.px(8)
            anchors.verticalCenter: parent.verticalCenter
            Repeater { model: root.padChips; Chip { label: modelData; anchors.verticalCenter: parent.verticalCenter } }
            Text {
                visible: root.padChips.length === 0
                text: "NONE"
                color: Theme.faint
                font.family: Theme.font
                font.pixelSize: Theme.px(20)
                font.weight: Font.Bold
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        Row {
            width: Theme.px(360)
            spacing: Theme.px(8)
            anchors.verticalCenter: parent.verticalCenter
            Repeater { model: root.keyChips; Chip { label: modelData; anchors.verticalCenter: parent.verticalCenter } }
            Text {
                visible: root.keyChips.length === 0
                text: root.hasKeys ? "NONE" : "PLAYER 1 ONLY"
                color: Theme.faint
                font.family: Theme.font
                font.pixelSize: Theme.px(20)
                font.weight: Font.Bold
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
    Text {
        visible: root.kind === "binding" && root.waiting
        anchors.right: parent.right
        anchors.rightMargin: Theme.px(26)
        anchors.verticalCenter: parent.verticalCenter
        text: root.waitText
        color: Theme.gold
        font.family: Theme.font
        font.pixelSize: Theme.px(23)
        font.weight: Font.Bold
        font.letterSpacing: Theme.px(1)
        SequentialAnimation on opacity {
            running: root.waiting
            loops: Animation.Infinite
            NumberAnimation { to: 0.45; duration: 500 }
            NumberAnimation { to: 1; duration: 500 }
        }
    }

    Row {
        visible: root.kind !== "binding"
        anchors.right: parent.right
        anchors.rightMargin: Theme.px(26)
        anchors.verticalCenter: parent.verticalCenter
        spacing: Theme.px(16)
        Text {
            visible: root.kind === "choice" || root.kind === "slider"
            text: "◀"
            color: root.current ? Theme.gold : "transparent"
            font.pixelSize: Theme.px(18)
            anchors.verticalCenter: parent.verticalCenter
            Hit {
                anchors.fill: parent
                anchors.margins: -Theme.px(12)
                onMoved: root.hovered()
                onClicked: { root.hovered(); root.nav("left") }
            }
        }
        Item {
            visible: root.kind === "slider"
            width: Theme.px(300)
            height: Theme.px(12)
            anchors.verticalCenter: parent.verticalCenter
            Rectangle { anchors.fill: parent; radius: height / 2; color: "#2b2420" }
            // a click sets the level there, in the steps of left and right
            Hit {
                anchors.fill: parent
                anchors.topMargin: -Theme.px(14)
                anchors.bottomMargin: -Theme.px(14)
                onMoved: root.hovered()
                onClicked: (m) => {
                    root.hovered()
                    root.changed(Math.round((Math.max(0, Math.min(1, m.x / width)) * 100 - root.amount) / 5))
                }
            }
            Rectangle {
                width: parent.width * root.amount / 100
                height: parent.height
                radius: height / 2
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: Theme.redDeep }
                    GradientStop { position: 1; color: Theme.red }
                }
            }
        }
        Text {
            text: root.kind === "choice" ? (root.values[root.choice] || "")
                : root.kind === "slider" ? root.amount + "%"
                : root.kind === "action" ? "▶"
                : root.value
            color: root.kind === "info" ? Theme.dim : Theme.gold
            font.family: Theme.font
            font.pixelSize: Theme.px(23)
            font.weight: Font.Bold
            font.letterSpacing: Theme.px(1)
            elide: Text.ElideMiddle
            width: Math.min(implicitWidth, Theme.px(1000))
            anchors.verticalCenter: parent.verticalCenter
        }
        Text {
            visible: root.kind === "choice" || root.kind === "slider"
            text: "▶"
            color: root.current ? Theme.gold : "transparent"
            font.pixelSize: Theme.px(18)
            anchors.verticalCenter: parent.verticalCenter
            Hit {
                anchors.fill: parent
                anchors.margins: -Theme.px(12)
                onMoved: root.hovered()
                onClicked: { root.hovered(); root.nav("right") }
            }
        }
    }

    function nav(a) {
        if (kind === "choice" || kind === "slider") {
            if (a === "left") { changed(-1); return true }
            if (a === "right") { changed(1); return true }
        }
        if (a === "accept" && (kind === "text" || kind === "action" || kind === "choice" || kind === "binding")) {
            if (kind === "choice") changed(1)
            else activated()
            return true
        }
        return false
    }
}
