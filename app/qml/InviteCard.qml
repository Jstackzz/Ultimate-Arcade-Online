import QtQuick

// A lobby invite, over whatever screen the player is on in the launcher: who invited them, to which lobby of which game
// (InviteAsk.qml has the card). A accepts (joins the lobby, wherever the player was: a game of their own is left
// first), B declines; ignored, it runs out (the server says when, 45 s). It takes the controller while it shows, as
// MATCH FOUND does. While a game's window is open the card is that window's (SearchOverlay.qml: a local game pauses
// under it), and the answer it gives comes here as the hub's inviteAnswered; in an online match the server sends no
// invites, and one that came before it waits for its end.
Item {
    id: root
    anchors.fill: parent
    property var app
    property bool joining: false  // ACCEPT sent: the lobby's room comes up when the server says the player is in
    readonly property var invite: online.invitation
    visible: !!invite.invite && !app.gameOpen  // in the launcher's window: a game plays in its own

    function nav(a) { ask.nav(a) }
    function answer(accept) { online.answerInvite(accept) }

    Timer { id: joinGuard; interval: 10000; onTriggered: root.joining = false }
    Timer {
        id: showRoom
        interval: 120
        // the lobby screens of the lobbies list put the room up themselves: only the others need it
        onTriggered: if (root.app.screenName !== "lobby" && root.app.screenName !== "game")
                         root.app.push("lobby", {game: library.game(online.lobby.game)})
    }
    Connections {
        target: online
        function onLobbyChanged() {
            if (root.joining && online.lobby.id) {
                root.joining = false
                showRoom.restart()
            }
        }
        // an answer, from this card or the game window's: ACCEPT ends a local game (the lobby's match takes the
        // emulator) and the room comes up once the server says the player is in
        function onInviteAnswered(accept) {
            if (!accept) return
            if (root.app.gameOpen) root.app.leaveGame()
            root.joining = true
            joinGuard.restart()
        }
        function onInviteReceived() {
            if (root.visible) return
            // in the game's window: its card has it, for a local game; an online match waits (no card there)
            if (root.app.gamePlaying && !gameHost.local)
                root.app.toast(online.invitation.from + " invited you to a lobby: answer after the match")
        }
    }

    InviteAsk {
        id: ask
        asking: root.visible
        invite: root.invite
        seconds: online.inviteSeconds
        held: () => input.anyHeld()
        onAnswered: (accept) => root.answer(accept)
    }
}
