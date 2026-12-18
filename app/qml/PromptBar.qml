import QtQuick

// The row of button hints along the bottom: [{action: "accept", text: "Select"}, ...]. Each is a button for the mouse too
// (all but the d-pad's): activated(action) is that button pressed.
Item {
    id: root
    property var items: []
    signal activated(string action)
    height: Theme.px(70)

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#00000000" }
            GradientStop { position: 1.0; color: "#cc000000" }
        }
    }
    Row {
        anchors.right: parent.right
        anchors.rightMargin: Theme.px(64)
        anchors.verticalCenter: parent.verticalCenter
        spacing: Theme.px(34)
        Repeater {
            model: root.items
            Item {
                id: prompt
                required property var modelData
                width: glyphs.width
                height: glyphs.height
                opacity: hit.enabled && hit.containsMouse ? 0.7 : 1
                Row {
                    id: glyphs
                    spacing: Theme.px(10)
                    ButtonGlyph {
                        action: prompt.modelData.action
                        size: Theme.px(32)
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Text {
                        text: prompt.modelData.text.toUpperCase()
                        color: Theme.text
                        font.family: Theme.font
                        font.pixelSize: Theme.px(20)
                        font.weight: Font.DemiBold
                        font.letterSpacing: Theme.px(1.5)
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
                Hit {
                    id: hit
                    anchors.fill: parent
                    anchors.margins: -Theme.px(8)
                    enabled: prompt.modelData.action !== "dpad"
                    onClicked: root.activated(prompt.modelData.action)
                }
            }
        }
    }
}
