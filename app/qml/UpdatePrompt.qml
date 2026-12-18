import QtQuick

// A newer release on GitHub (C++'s "updater", Updater.h), over the menus: its version and the first lines of its
// release notes. A updates now (a bar while it downloads and unpacks, then the app closes and starts again as the new
// version), B is later (or stops a download). Main.qml passes it the controller's actions while it is up. It also
// shows the updater's toasts ("Updated to 0.2.0").
Item {
    id: root
    property var app
    anchors.fill: parent
    visible: updater.prompt && !(app && app.gameOpen)  // not while a game runs: updating closes the app
    readonly property string phase: updater.state
    readonly property bool busy: phase === "downloading" || phase === "unpacking"
    readonly property bool going: phase === "ready" || phase === "restarting"
    // just up: the buttons do nothing for a moment (START pressed at the title as it comes up must not update)
    property double shownAt: 0
    onVisibleChanged: if (visible) shownAt = Date.now()
    // unpacked: it goes in once this is up again (not in the middle of a game)
    readonly property bool installNow: visible && phase === "ready"
    onInstallNowChanged: if (installNow) updater.install()

    function nav(a) {
        if (Date.now() - shownAt < 600) return
        if (phase === "available" || phase === "failed") {
            if (a === "accept") updater.update()
            else if (a === "back") updater.later()
        } else if (busy && a === "back") {
            updater.later()
        }
    }
    function mb(bytes) { return (bytes / 1048576).toFixed(1) }

    Connections {
        target: updater
        function onNotice(text) { if (root.app) root.app.toast(text) }
    }

    // a button with its controller glyph: the main one red and gold, the other dark
    component Choice: Rectangle {
        id: choice
        property string action
        property string label
        property bool primary: false
        signal clicked()
        width: Math.max(Theme.px(230), inner.implicitWidth + Theme.px(56))
        height: Theme.px(66)
        radius: Theme.px(6)
        border.width: primary ? Theme.px(2) : Theme.px(1)
        border.color: primary ? Theme.gold : Theme.line
        gradient: Gradient {
            GradientStop { position: 0.0; color: choice.primary ? "#b3161c" : "#1a1412" }
            GradientStop { position: 1.0; color: choice.primary ? "#5a090c" : "#100c0b" }
        }
        Hit { anchors.fill: parent; onClicked: choice.clicked() }
        Row {
            id: inner
            anchors.centerIn: parent
            spacing: Theme.px(14)
            ButtonGlyph {
                action: choice.action
                size: Theme.px(34)
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: choice.label
                color: choice.primary ? "white" : Theme.text
                font.family: Theme.font
                font.pixelSize: Theme.px(24)
                font.weight: Font.Bold
                font.letterSpacing: Theme.px(2.5)
            }
        }
    }

    Rectangle { anchors.fill: parent; color: "#d8000000" }
    MouseBack { modal: true }  // a right click is B: later
    Rectangle {
        anchors.centerIn: parent
        width: Theme.px(1000)
        height: col.implicitHeight + Theme.px(84)
        radius: Theme.px(14)
        color: Theme.panel
        border.color: Theme.gold
        border.width: Theme.px(3)
        Column {
            id: col
            anchors.centerIn: parent
            width: parent.width - Theme.px(120)
            spacing: Theme.px(18)
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: root.phase === "failed" ? "UPDATE FAILED"
                    : root.phase === "downloading" ? "DOWNLOADING"
                    : root.phase === "unpacking" ? "UNPACKING"
                    : root.going ? "INSTALLING" : "UPDATE AVAILABLE"
                color: root.phase === "failed" ? Theme.bad : Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(22)
                font.weight: Font.Bold
                font.letterSpacing: Theme.px(4)
            }
            // made when the prompt comes up, with its text: GoldText's glow goes out of place when its text changes
            // after it was first drawn
            Loader {
                anchors.horizontalCenter: parent.horizontalCenter
                active: root.visible
                sourceComponent: GoldText {
                    text: "VERSION " + updater.version
                    pixelSize: Theme.px(68)
                    weight: Font.Black
                    spacing: Theme.px(5)
                }
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "YOU HAVE " + updater.currentVersion
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(20)
                font.weight: Font.DemiBold
                font.letterSpacing: Theme.px(2)
            }

            // what is new: the release notes' first lines (their headings in gold)
            Rectangle {
                width: parent.width
                height: notes.implicitHeight + Theme.px(36)
                visible: root.phase !== "failed" && !root.going && updater.notes !== ""
                radius: Theme.px(8)
                color: "#0b0908"
                border.color: Theme.line
                border.width: Theme.px(1)
                Column {
                    id: notes
                    x: Theme.px(24)
                    y: Theme.px(18)
                    width: parent.width - Theme.px(48)
                    spacing: Theme.px(8)
                    Repeater {
                        model: updater.notes.split("\n")
                        Item {
                            id: line
                            required property string modelData
                            // a point ("•  text", "1. text"): its mark, and its text indented under it
                            readonly property var point: /^(•|\d+\.)\s+(.*)$/.exec(modelData)
                            readonly property bool heading: !point && modelData === modelData.toUpperCase()
                            width: notes.width
                            height: body.implicitHeight
                            Text {
                                visible: !!line.point
                                text: line.point ? line.point[1] : ""
                                color: Theme.gold
                                font: body.font
                            }
                            Text {
                                id: body
                                x: line.point ? Theme.px(28) : 0
                                width: parent.width - x
                                text: line.point ? line.point[2] : line.modelData
                                wrapMode: Text.Wrap
                                maximumLineCount: 2
                                elide: Text.ElideRight
                                color: line.heading ? Theme.gold : Theme.text
                                font.family: Theme.font
                                font.pixelSize: Theme.px(line.heading ? 20 : 19)
                                font.weight: line.heading ? Font.Bold : Font.Normal
                                font.letterSpacing: line.heading ? Theme.px(2) : 0
                            }
                        }
                    }
                }
            }

            // why it failed
            Text {
                width: parent.width
                visible: root.phase === "failed"
                text: updater.error
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: Theme.text
                font.family: Theme.font
                font.pixelSize: Theme.px(22)
            }

            // the download, then the unpacking and the restart
            Column {
                width: parent.width
                spacing: Theme.px(12)
                visible: root.busy || root.going
                Rectangle {
                    width: parent.width
                    height: Theme.px(24)
                    radius: height / 2
                    color: "#0b0908"
                    border.color: Theme.line
                    border.width: Theme.px(1)
                    Rectangle {
                        readonly property real fraction: root.phase === "downloading"
                            ? (updater.total > 0 ? Math.min(1, updater.received / updater.total) : 0) : 1
                        property real pulse: 1
                        x: Theme.px(4)
                        y: Theme.px(4)
                        height: parent.height - Theme.px(8)
                        width: Math.max(height, (parent.width - Theme.px(8)) * fraction)
                        radius: height / 2
                        // unpacking and restarting have no measure: the full bar breathes
                        opacity: root.phase === "downloading" ? 1 : pulse
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0.0; color: Theme.goldDeep }
                            GradientStop { position: 1.0; color: Theme.gold }
                        }
                        Behavior on width { NumberAnimation { duration: 180 } }
                        SequentialAnimation on pulse {
                            running: root.visible && root.phase !== "downloading"
                            loops: Animation.Infinite
                            NumberAnimation { to: 0.45; duration: 600; easing.type: Easing.InOutSine }
                            NumberAnimation { to: 1.0; duration: 600; easing.type: Easing.InOutSine }
                        }
                    }
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: root.phase === "downloading" ? root.mb(updater.received) + " OF " + root.mb(updater.total) + " MB"
                        : root.phase === "unpacking" ? "UNPACKING THE FILES"
                        : "THE APP CLOSES AND STARTS AGAIN AS " + updater.version
                    color: Theme.dim
                    font.family: Theme.font
                    font.pixelSize: Theme.px(20)
                    font.weight: Font.DemiBold
                    font.letterSpacing: Theme.px(2)
                }
            }

            Item { width: 1; height: Theme.px(4) }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: Theme.px(24)
                visible: !root.going
                Choice {
                    visible: root.phase === "available" || root.phase === "failed"
                    action: "accept"
                    label: root.phase === "failed" ? "TRY AGAIN" : "UPDATE NOW"
                    primary: true
                    onClicked: root.nav("accept")
                }
                Choice {
                    action: "back"
                    label: root.busy ? "CANCEL" : "LATER"
                    onClicked: root.nav("back")
                }
            }
        }
    }
}
