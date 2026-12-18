import QtQuick

// The first moments of a card that asks the player something (OPPONENT FOUND, a lobby invite): it takes no answer in
// its first quietMs, nor while any button or key that was pressed before it came up is still held, so what the player
// was pressing in a fight cannot answer it. Project 3DO's "kFoundQuiet" (its online.cpp), kept in one place for the
// cards of both programs.
//
//     QuietStart { id: quiet; active: card.asking; held: () => input.anyHeld() }
//     ... if (quiet.quiet) return          // in the card's nav()
Item {
    id: root
    property bool active: false          // the card is asking now
    property int quietMs: 1900
    property var held: () => false       // a button or key is down (InputHub.anyHeld)
    property bool quiet: true            // true until the card takes answers
    visible: false

    onActiveChanged: {
        if (active) {
            quiet = true
            timer.interval = quietMs
            timer.restart()
        } else {
            timer.stop()
        }
    }
    Timer {
        id: timer
        repeat: true
        onTriggered: {
            if (root.held()) { interval = 50; return }   // wait until everything is let go
            interval = root.quietMs
            root.quiet = false
            stop()
        }
    }
}
