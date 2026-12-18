import QtQuick

// Training while a Ranked or Kasual search waits (Settings, ONLINE, Training while searching): as a search starts (the
// player's, or the same search again after a series), that game's Training opens in the game's window, unless a game is
// open there already. While it searches, and once a match is found, the game's screen says so (SearchOverlay.qml); the
// match then takes that window over (Main.qml's onLinkStarted), the one game core going from Training to the match
// (GameSession::playLink stops one before it starts the other). A cancelled search leaves Training running: the player
// leaves it from its pause menu.
Item {
    id: root
    property var app            // the launcher's window (Main.qml)
    property var gameWindow     // the game's window (GameWindow.qml)
    property string last: ""    // the matchmaking phase before its last change
    property bool afterMatch: false  // the search again began while the match's window was still closing

    function train() {
        if (online.phase !== "searching" || root.app.gameOpen) return
        const game = library.game(online.searchGame)
        if (game.ready) root.app.startGame(game.set, "training")
    }

    Component.onCompleted: last = online.phase
    Connections {
        target: online
        function onMatchChanged() {
            const was = root.last
            const now = online.phase
            root.last = now
            if (now !== "searching") root.afterMatch = false
            // a new search: a match that fell through (found, connecting) puts the same one back in the queue
            if (now !== "searching" || was === "searching" || was === "found" || was === "connecting") return
            if (!appSettings.trainWhileSearching) return
            if (root.app.gameOpen) root.afterMatch = root.gameWindow.mode === "link"  // a local game stays as it is
            else root.train()
        }
    }
    Connections {
        target: root.gameWindow
        function onVisibleChanged() {
            if (root.gameWindow.visible || !root.afterMatch) return
            root.afterMatch = false
            Qt.callLater(root.train)  // once the launcher has closed the match's window (Main.qml's closeGame)
        }
    }
}
