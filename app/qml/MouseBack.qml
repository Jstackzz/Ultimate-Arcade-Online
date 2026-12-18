import QtQuick

// The mouse's part of a whole screen, laid under its items (or over everything, as modal, for an overlay): a right click is
// B (down and up, as a held button: MATCH FOUND's decline), and the wheel is stepped(dy, dx) in notches (dy > 0: up).
// modal: it takes the left button, the hover and the wheel too, so nothing under the overlay sees them.
MouseArea {
    id: root
    property bool modal: false
    signal stepped(int dy, int dx)
    property real accY: 0
    property real accX: 0
    anchors.fill: parent
    acceptedButtons: modal ? Qt.AllButtons : Qt.RightButton
    hoverEnabled: modal
    // (while a press is waited for, CONTROLS' remapping, B only cancels that: the hub keeps its nav back, and so does this)
    onPressed: (m) => {
        if (m.button !== Qt.RightButton) return
        if (input.listening) input.stopListening()
        else input.nav("back")
    }
    onReleased: (m) => { if (m.button === Qt.RightButton && !input.listening) input.navReleased("back") }
    onWheel: (w) => {
        // a notch is 120; a touchpad sends small ones that add up
        accY += w.angleDelta.y
        accX += w.angleDelta.x
        const dy = Math.trunc(accY / 120), dx = Math.trunc(accX / 120)
        accY -= dy * 120
        accX -= dx * 120
        if (dy !== 0 || dx !== 0) stepped(dy, dx)
        w.accepted = true
    }
}
