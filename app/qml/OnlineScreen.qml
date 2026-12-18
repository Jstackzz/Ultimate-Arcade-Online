import QtQuick
import QtQuick.Controls

// The online hub for one game, on the MK3D server (Oracle Cloud): Ranked, Kasual, lobbies, Online Practice and the
// leaderboard need an account; Direct Connect plays by address with no server. Y signs out.
Item {
    id: root
    property var app
    property var game: ({})
    property int index: 0
    readonly property int columns: 3
    readonly property bool signedIn: online.state === "signedIn"
    readonly property var counts: online.gameCounts[root.game.id] || ({})
    readonly property var tiles: [
        {id: "ranked", symbol: "♛", title: "RANKED", description: "First to 3 wins takes the set. Your Elo gives your rank, from Beginner up.",
         status: (counts.searching || 0) + " SEARCHING  ·  " + (counts.matches || 0) + " PLAYING"},
        {id: "kasual", symbol: "⚔", title: "KASUAL", description: "Quick matches against anyone, with rematches.",
         status: (counts.searching || 0) + " SEARCHING  ·  " + (counts.matches || 0) + " PLAYING"},
        {id: "lobbies", symbol: "⌂", title: "LOBBIES", description: "Make a room or join one: play friends by code, with chat.",
         status: (counts.lobbies || 0) + " IN LOBBIES"},
        {id: "players", symbol: "☺", title: "PLAYERS ONLINE", description: "Who is on, in which game, and each game's chat room.",
         status: online.onlineCount + " ONLINE  ·  " + (counts.playing || 0) + " PLAYING"},
        {id: "tournaments", symbol: "♜", title: "TOURNAMENTS", description: "Brackets of 8 or 16 players, single or double elimination.",
         status: online.tournaments.available ? online.tournaments.openCount(root.game.id) + " OPEN" : "NOT ON THIS SERVER"},
        {id: "practice", symbol: "✦", title: "ONLINE PRACTICE", description: "A private room for two: fight as long as you like, no records kept.",
         status: "BY CODE"},
        {id: "direct", symbol: "⇄", title: "DIRECT CONNECT", description: "Host or join by address. Rollback netcode, no server.",
         status: "NO ACCOUNT NEEDED"},
        {id: "leaderboard", symbol: "☰", title: "LEADERBOARD", description: "Everyone's rank and record in this game.",
         status: ""}
    ]
    readonly property var prompts: signedIn
        ? [{action: "accept", text: "Select"}, {action: "option", text: "Sign out"}, {action: "back", text: "Back"}]
        : [{action: "accept", text: "Select"}, {action: "back", text: "Back"}]

    // the player's card for this game (the profile's stats, asked again after each set and Kasual match)
    readonly property var kombat: ((online.myProfile.stats || ({}))[root.game.id] || ({})).kombat || ({})
    readonly property var ranked: kombat.ranked || ({})
    readonly property var casual: kombat.casual || ({})
    readonly property var respect: kombat.respect || ({})
    // what the next rank wants: "EXPERT AT 775 ELO", "FIGHTER AT 4 WINS" (the server's word, never worked out here)
    readonly property string nextText: {
        const n = ranked.next
        if (!n || !n.title) return ""
        const need = []
        if (n.elo !== undefined && n.elo !== null) need.push(n.elo + " ELO")
        if (n.wins !== undefined && n.wins !== null) need.push(n.wins + " WINS")
        return String(n.title).toUpperCase() + " AT " + need.join(" AND ")
    }

    StackView.onActivated: { online.connectServer(); refreshTournaments() }
    Component.onCompleted: { online.connectServer(); refreshTournaments() }
    function refreshTournaments() { if (signedIn && game.id) online.tournaments.refresh(game.id) }
    onSignedInChanged: refreshTournaments()

    function open(id) {
        if (id === "direct") { app.push("direct", {game: root.game}); return }
        const props = {game: root.game}
        let screen = "lobbies"
        if (id === "ranked" || id === "kasual") { screen = "match"; props.ranked = id === "ranked" }
        else if (id === "practice") props.practice = true
        else if (id === "players") screen = "players"
        else if (id === "tournaments") screen = "tournaments"
        else if (id === "leaderboard") screen = "board"
        if (!signedIn) app.push("signin", {next: screen, nextProps: props})
        else app.push(screen, props)
    }
    function nav(a) {
        if (a === "left" && index % columns > 0) index--
        else if (a === "right" && index % columns < columns - 1 && index + 1 < tiles.length) index++
        else if (a === "up" && index >= columns) index -= columns
        else if (a === "down" && index + columns < tiles.length) index += columns
        else if (a === "down" && index + columns >= tiles.length && Math.floor(index / columns) < Math.floor((tiles.length - 1) / columns))
            index = tiles.length - 1
        else if (a === "back") app.pop()
        else if (a === "option" && signedIn) { online.signOut(); app.toast("Signed out") }
        else if (a === "accept" || a === "start") open(tiles[index].id)
    }

    Column {
        anchors.left: parent.left
        anchors.leftMargin: Theme.px(96)
        anchors.top: parent.top
        anchors.topMargin: Theme.px(70)
        spacing: Theme.px(6)
        Text {
            text: (root.game.title || "").toUpperCase()
            color: Theme.dim
            font.family: Theme.font
            font.pixelSize: Theme.px(22)
            font.weight: Font.Bold
            font.letterSpacing: Theme.px(4)
        }
        GoldText {
            text: "ONLINE"
            pixelSize: Theme.px(84)
            weight: Font.Black
            spacing: Theme.px(8)
        }
    }

    AccountChip {
        id: chip
        game: root.game.id
        anchors.right: parent.right
        anchors.rightMargin: Theme.px(96)
        anchors.top: parent.top
        anchors.topMargin: Theme.px(96)
    }

    // the player's card: name, the badge with the Elo, RANKED and KASUAL wins and losses (and the Respect Points a
    // King of the Hill lobby gave them, once rated)
    Rectangle {
        id: card
        visible: root.signedIn && !!root.ranked.title
        anchors.right: chip.left
        anchors.rightMargin: Theme.px(28)
        anchors.verticalCenter: chip.verticalCenter
        width: cardRow.implicitWidth + Theme.px(52)
        height: Theme.px(124)
        radius: Theme.px(14)
        color: "#e0110d0c"
        border.color: Theme.line
        border.width: Theme.px(2)
        Row {
            id: cardRow
            anchors.centerIn: parent
            spacing: Theme.px(26)
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: Theme.px(2)
                RankBadge { anchors.horizontalCenter: parent.horizontalCenter; title: root.ranked.title; h: Theme.px(68) }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: (root.ranked.elo !== undefined ? root.ranked.elo : "") + " ELO"
                    color: Theme.goldLight
                    font.family: Theme.font
                    font.pixelSize: Theme.px(20)
                    font.weight: Font.Bold
                    font.letterSpacing: Theme.px(2)
                }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: Theme.px(6)
                Text {
                    text: online.account.toUpperCase()
                    color: Theme.text
                    font.family: Theme.font
                    font.pixelSize: Theme.px(30)
                    font.weight: Font.Black
                    font.letterSpacing: Theme.px(3)
                }
                Row {
                    spacing: Theme.px(34)
                    Repeater {
                        model: [
                            {label: "RANKED", text: (root.ranked.wins || 0) + " – " + (root.ranked.losses || 0), show: true},
                            {label: "KASUAL", text: (root.casual.wins || 0) + " – " + (root.casual.losses || 0), show: true},
                            {label: "RESPECT", text: String(root.respect.points || 0), show: (root.respect.ratings || 0) > 0}
                        ]
                        Column {
                            required property var modelData
                            visible: modelData.show
                            Text {
                                text: modelData.label
                                color: Theme.dim
                                font.family: Theme.font
                                font.pixelSize: Theme.px(15)
                                font.weight: Font.Bold
                                font.letterSpacing: Theme.px(2)
                            }
                            Text {
                                text: modelData.text
                                color: Theme.text
                                font.family: Theme.font
                                font.pixelSize: Theme.px(27)
                                font.weight: Font.Bold
                                font.letterSpacing: Theme.px(1)
                            }
                        }
                    }
                }
                Text {
                    visible: root.nextText !== ""
                    text: "NEXT: " + root.nextText
                    color: Theme.faint
                    font.family: Theme.font
                    font.pixelSize: Theme.px(16)
                    font.weight: Font.DemiBold
                    font.letterSpacing: Theme.px(1.5)
                }
            }
        }
    }

    Grid {
        anchors.centerIn: parent
        anchors.verticalCenterOffset: Theme.px(70)
        columns: root.columns
        spacing: Theme.px(32)
        Repeater {
            model: root.tiles
            Tile {
                required property var modelData
                required property int index
                symbol: modelData.symbol
                title: modelData.title
                description: modelData.description
                status: modelData.id === "direct" || root.signedIn ? modelData.status : "SIGN IN TO PLAY"
                locked: modelData.id !== "direct" && !root.signedIn
                current: index === root.index
                onHovered: root.index = index
                onClicked: { root.index = index; root.nav("accept") }
            }
        }
    }
}
