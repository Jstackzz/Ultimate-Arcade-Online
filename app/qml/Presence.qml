import QtQuick

// What the server shows of this player in PLAYERS ONLINE: the game the menus are on, and the game they are in. The
// MK3D launcher sends the same (MainWindow::sendPresence): `game` the game shown, `playing` the one open. Here the game
// is the one whose screens the player is on (the online hub, lobbies, its chat room, its own play), the carousel's on the
// home screen, the last one seen on the title and settings screens. `playing` is that game on every screen of it, and
// nothing on the title, home and settings screens: the player is then "in a menu", and not free for an invite.
// OnlineHub sends it only when it changes, and again after each sign-in.
Item {
    id: root
    property var screens
    property var gameWindow  // GameWindow: a game plays in its own window, beside the launcher's screens
    property string lastGame: ""

    function report() {
        const top = screens ? screens.currentItem : null
        if (!top) return
        let game = ""
        let playing = ""
        if (gameWindow && gameWindow.visible && gameWindow.set) {  // a game is open: that one, whatever the menus show
            game = playing = gameWindow.set
        } else if (top.gameIndex !== undefined) {   // the home screen: the carousel's game
            game = top.game && top.game.id ? top.game.id : ""
        } else if (top.game && top.game.id) {       // a game's online screens
            game = playing = top.game.id
        }
        if (game !== "") lastGame = game
        else game = lastGame
        if (game === "") game = "umk3"
        online.setPresence(game, playing)
    }

    Connections {
        target: root.screens
        function onCurrentItemChanged() { root.report() }
    }
    // the screens' own game can change under them (the chat room's LB and RB); and the sign-in comes later
    Timer { interval: 1000; repeat: true; running: true; onTriggered: root.report() }
}
