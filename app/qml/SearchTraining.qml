import QtQuick

// Training while a Ranked or Kasual search waits (Settings, ONLINE, Training while searching): as a search starts (the
// player's, or the same search again after a series), that game's Training opens in the game's window, unless a game is
// open there already. While it searches, and once a match is found, the game's screen says so (SearchOverlay.qml); the
// match then takes that window over (Main.qml's onLinkStarted), the one game core going from Training to the match
// (GameSession::playLink stops one before it starts the other). A cancelled search leaves Training running: the player
// leaves it from its pause menu.
//
// After a series (AfterMatch.qml) the game's window stays up with the series' screen (its mode "after"): the search that
// goes on takes that window over with Training, in place; without Training it goes, and the launcher's own screen shows
// the search (and its MATCH FOUND card, which the series' screen has no place for).
Item {
    id: root
    property var app            // the launcher's window (Main.qml)
    property var gameWindow     // the game's window (GameWindow.qml)
    property string last: ""    // the matchmaking phase before its last change

    function train() {
        if (online.phase !== "searching" || root.app.gamePlaying) return
        const game = library.game(online.searchGame)
        if (game.ready) root.app.startGame(game.set, "training")
    }
    // a search while the series' screen is up (the search went on after the set, or LEAVE chose it)
    function afterSeries() {
        if (online.phase !== "searching" || root.gameWindow.mode !== "after") return
        if (appSettings.trainWhileSearching) train()
        else root.app.leaveGame()
    }

    Component.onCompleted: last = online.phase
    Connections {
        target: online
        function onMatchChanged() {
            const was = root.last
            const now = online.phase
            root.last = now
            // a new search: a match that fell through (found, connecting) puts the same one back in the queue
            if (now !== "searching" || was === "searching" || was === "found" || was === "connecting") return
            if (root.app.gameOpen) { root.afterSeries(); return }  // a local game stays as it is; the series' screen goes
            if (appSettings.trainWhileSearching) root.train()
        }
    }
    Connections {
        target: root.gameWindow
        // the search again began while the match's game was still in the window (the series' screen comes up once it
        // is parked)
        function onModeChanged() { root.afterSeries() }
    }
}
