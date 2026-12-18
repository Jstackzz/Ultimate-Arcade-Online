import QtQuick

// A place the mouse works on, for a menu item: hovering makes it the selection (moved(), only when the pointer really
// moves: MousePos.qml), a left click is A on it (clicked(), the MouseArea's own). The screens wire both to the same index
// and activate functions the controller uses. hoverDelay: the pointer must rest this many ms over it first (the
// carousel turns when a card is chosen, and must not run off after a moving pointer).
MouseArea {
    id: hit
    property int hoverDelay: 0
    signal moved()
    hoverEnabled: true
    acceptedButtons: Qt.LeftButton
    cursorShape: Qt.PointingHandCursor
    onPositionChanged: (m) => {
        const p = hit.mapToItem(null, m.x, m.y)
        const px = Math.round(p.x), py = Math.round(p.y)  // (an item on the move gives the same place to a hair's width)
        if (px === MousePos.x && py === MousePos.y) return  // the items moved, not the pointer
        MousePos.x = px
        MousePos.y = py
        if (hoverDelay > 0) delay.restart()
        else moved()
    }
    onExited: delay.stop()
    Timer { id: delay; interval: hit.hoverDelay; onTriggered: if (hit.containsMouse) hit.moved() }
}
