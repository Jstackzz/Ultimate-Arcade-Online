import QtQuick

// Brings a tournament's room up wherever the player is: one made or joined from its list, or one the server gives back
// after the connection dropped (it keeps a player's place for a minute) or the app was restarted. The room goes away by
// itself once the player is no longer in the tournament (left, or it closed).
Item {
    id: root
    property var app
    property var screens  // the StackView of the launcher's screens
    readonly property var tour: online.tournaments

    function show() {
        if (!tour.inTournament) return
        const top = screens.currentItem
        if (top && top.objectName === "tournament") return
        app.push("tournament", {game: library.game(tour.current.game)})
    }
    Connections {
        target: root.tour
        function onCurrentChanged() { Qt.callLater(root.show) }
    }
}
