import QtQuick

// A rank's badge: the picture ranks/<title>.png (384x160, kept in its own shape), as Project 3DO shows it. Give the
// title as the server sends it ("Chosen One", "MK King") and the height:
//
//     RankBadge { title: online.found.opponent_title || (online.found.opponent || {}).title; h: Theme.px(64) }
//
// The width follows the picture (about 2.4 times the height). A title with no picture (a rank the server added since)
// shows as its name in small letters; an empty or missing title shows nothing and takes no room. Never work a title
// out from an Elo: wins count too (the first three wins are Beginner), and the server's word is the one shown.
Item {
    id: root
    property var title: ""          // the rank's name; null and undefined count as none
    property real h: Theme.px(48)   // the height (the picture is 2.4 times as wide)
    property color wordColor: Theme.dim
    readonly property string name: root.title ? String(root.title) : ""
    readonly property bool hasPicture: pic.status === Image.Ready

    visible: root.name !== ""
    implicitHeight: root.name === "" ? 0 : root.h
    implicitWidth: root.name === "" ? 0 : (root.hasPicture ? pic.width : word.implicitWidth)
    width: implicitWidth
    height: implicitHeight

    Image {
        id: pic
        height: root.h
        width: implicitHeight > 0 ? height * implicitWidth / implicitHeight : 0
        source: root.name === "" ? "" : "../ranks/" + root.name.toLowerCase().replace(/[^a-z0-9]+/g, "-") + ".png"
        sourceSize.height: Math.ceil(root.h * 2)   // plenty for a sharp picture on a high-resolution screen
        fillMode: Image.PreserveAspectFit
        mipmap: true
        smooth: true
    }
    Text {  // a rank without a picture
        id: word
        visible: root.name !== "" && !root.hasPicture
        anchors.verticalCenter: parent.verticalCenter
        text: root.name.toUpperCase()
        color: root.wordColor
        font.family: Theme.font
        font.pixelSize: Math.max(Theme.px(14), root.h * 0.42)
        font.weight: Font.Bold
        font.letterSpacing: Theme.px(2)
    }
}
