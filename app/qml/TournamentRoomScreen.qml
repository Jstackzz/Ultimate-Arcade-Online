import QtQuick
import QtQuick.Controls

// Inside a tournament (the room, the bracket and the results in one): who is in, the bracket round by round with the
// results as they come in and the player's own match lit, and at the end the winner and the places. READY says the
// player's match may start (it begins in the game's window, as a lobby's does, and comes back here); the server forfeits
// a player who is not ready in time. LB / RB turn the pages, B leaves (asking first once it has started).
Item {
    id: root
    objectName: "tournament"
    property var app
    property var game: ({})
    property int index: 0            // the button
    property string page: "players"
    property bool confirmLeave: false
    property int confirmIndex: 1     // 0 LEAVE, 1 STAY
    readonly property var tour: online.tournaments
    readonly property var t: tour.current
    readonly property string state: t.state || ""
    readonly property bool isDouble: !!t.double
    readonly property var self: tour.me
    readonly property bool alive: tour.inTournament && !self.eliminated && !self.out
    readonly property var pages: {
        const p = ["players"]
        if (state !== "open") p.push("bracket")
        if (isDouble && state !== "open") p.push("losers")
        if (state === "done") p.push("results")
        return p
    }
    readonly property var buttons: {
        const b = []
        if (state === "running") {
            if (tour.myMatch.state === "ready") b.push(tour.matchReady ? "NOT READY" : "READY")
            else if (tour.playingMatches.length > 0) b.push("WATCH")
        }
        if (state === "open" && tour.isHost) { b.push("START"); b.push("SHUFFLE") }
        b.push("CHAT")
        b.push("LEAVE")
        return b
    }
    readonly property bool myTurn: tour.canReady && !tour.matchReady
    readonly property var prompts: confirmLeave ? [{action: "accept", text: "Select"}, {action: "back", text: "Stay"}]
        : [{action: "accept", text: "Select"}, {action: "tabLeft", text: "Page"}, {action: "tabRight", text: "Page"},
           {action: "back", text: state === "done" ? "Leave" : "Leave tournament"}]

    function pageTitle(p) {
        return p === "players" ? "PLAYERS" : p === "bracket" ? (isDouble ? "WINNERS" : "BRACKET")
             : p === "losers" ? "LOSERS" : "RESULTS"
    }
    function bracketRounds(which) {
        return tour.rounds.filter(r => which === "losers" ? r.bracket === "L" : r.bracket !== "L")
    }
    function showFor(s) { page = s === "running" ? "bracket" : s === "done" ? "results" : "players" }
    onStateChanged: showFor(state)
    Component.onCompleted: showFor(state)
    onMyTurnChanged: if (myTurn) { index = 0; confirmLeave = false }

    Connections {
        target: root.tour
        function onCurrentChanged() {
            if (!root.tour.inTournament && root.StackView.status !== StackView.Inactive) root.app.pop()
        }
    }

    function leave() {
        if (alive && state === "running") { confirmLeave = true; confirmIndex = 1 }
        else tour.leave()
    }
    function act(label) {
        if (label === "READY") tour.setReady(true)
        else if (label === "NOT READY") tour.setReady(false)
        else if (label === "START") { if (tour.canStart) tour.start(); else app.toast("A tournament starts with at least " + (t.min_players || 4) + " players") }
        else if (label === "SHUFFLE") tour.shuffle()
        else if (label === "WATCH") tour.watchMatch(tour.playingMatches[0].id)
        else if (label === "CHAT") app.keyboard("Say something to the tournament", "", false, 120, (x) => tour.say(x), {keepCase: true})
        else if (label === "LEAVE") leave()
    }
    function nav(a) {
        if (confirmLeave) {
            if (a === "left" || a === "right") confirmIndex = 1 - confirmIndex
            else if (a === "back") confirmLeave = false
            else if (a === "accept" || a === "start") {
                confirmLeave = false
                if (confirmIndex === 0) tour.leave()
            }
            return
        }
        const at = pages.indexOf(page)
        if (a === "tabLeft") page = pages[(at + pages.length - 1) % pages.length]
        else if (a === "tabRight") page = pages[(at + 1) % pages.length]
        else if (a === "left") index = (index + buttons.length - 1) % buttons.length
        else if (a === "right") index = (index + 1) % buttons.length
        else if (a === "back") leave()
        else if (a === "accept" || a === "start") act(buttons[Math.min(index, buttons.length - 1)])
    }
    onButtonsChanged: if (index >= buttons.length) index = buttons.length - 1

    // the title
    Column {
        anchors.left: parent.left
        anchors.leftMargin: Theme.px(96)
        anchors.top: parent.top
        anchors.topMargin: Theme.px(60)
        spacing: Theme.px(6)
        Text {
            text: (root.game.title || "").toUpperCase() + "  ·  TOURNAMENT  ·  " +
                  (root.isDouble ? "DOUBLE" : "SINGLE") + " ELIMINATION  ·  " + (root.t.size || 8) + " PLAYERS"
            color: Theme.dim
            font.family: Theme.font
            font.pixelSize: Theme.px(22)
            font.weight: Font.Bold
            font.letterSpacing: Theme.px(3)
        }
        GoldText {
            text: (root.t.name || "TOURNAMENT").toUpperCase()
            pixelSize: Theme.px(64)
            weight: Font.Black
            spacing: Theme.px(5)
        }
    }
    // the code (and a private one's password), to give a friend
    Rectangle {
        anchors.right: parent.right
        anchors.rightMargin: Theme.px(96)
        anchors.top: parent.top
        anchors.topMargin: Theme.px(64)
        width: codeRow.implicitWidth + Theme.px(60)
        height: Theme.px(104)
        radius: Theme.px(10)
        color: "#e0110d0c"
        border.color: Theme.gold
        border.width: Theme.px(2)
        Row {
            id: codeRow
            anchors.centerIn: parent
            spacing: Theme.px(36)
            Column {
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "CODE"
                    color: Theme.dim
                    font.family: Theme.font
                    font.pixelSize: Theme.px(16)
                    font.weight: Font.Bold
                    font.letterSpacing: Theme.px(4)
                }
                Text {
                    text: root.t.id || ""
                    color: Theme.goldLight
                    font.family: Theme.font
                    font.pixelSize: Theme.px(48)
                    font.weight: Font.Black
                    font.letterSpacing: Theme.px(8)
                }
            }
            Column {
                visible: root.tour.password !== ""
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "PASSWORD"
                    color: Theme.dim
                    font.family: Theme.font
                    font.pixelSize: Theme.px(16)
                    font.weight: Font.Bold
                    font.letterSpacing: Theme.px(4)
                }
                Text {
                    text: root.tour.password
                    color: Theme.goldLight
                    font.family: Theme.font
                    font.pixelSize: Theme.px(48)
                    font.weight: Font.Black
                    font.letterSpacing: Theme.px(6)
                }
            }
        }
    }

    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: Theme.px(200)
        spacing: Theme.px(26)

        // the room: what is going on, the pages
        Rectangle {
            id: main
            width: Theme.px(1250)
            height: Theme.px(640)
            radius: Theme.px(12)
            color: "#e0110d0c"
            border.color: Theme.line
            clip: true

            // what to do now
            Rectangle {
                id: banner
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: Theme.px(16)
                height: Theme.px(66)
                radius: Theme.px(8)
                color: root.myTurn ? "#3a2410" : root.state === "done" && root.tour.champion === online.account ? "#3a2a10" : "#1a1412"
                border.color: root.myTurn || root.state === "done" ? Theme.gold : Theme.line
                border.width: root.myTurn ? Theme.px(3) : Theme.px(1)
                SequentialAnimation on opacity {
                    running: root.myTurn
                    loops: Animation.Infinite
                    NumberAnimation { to: 0.7; duration: 600 }
                    NumberAnimation { to: 1; duration: 600 }
                }
                Text {
                    anchors.fill: parent
                    anchors.leftMargin: Theme.px(22)
                    anchors.rightMargin: Theme.px(22)
                    verticalAlignment: Text.AlignVCenter
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    text: root.tour.statusText.toUpperCase()
                    color: root.myTurn || root.state === "done" ? Theme.goldLight : Theme.text
                    font.family: Theme.font
                    font.pixelSize: Theme.px(24)
                    font.weight: Font.Bold
                    font.letterSpacing: Theme.px(1.5)
                }
            }
            // the pages
            Row {
                id: tabs
                anchors.left: parent.left
                anchors.leftMargin: Theme.px(16)
                anchors.top: banner.bottom
                anchors.topMargin: Theme.px(12)
                spacing: Theme.px(10)
                ButtonGlyph { action: "tabLeft"; size: Theme.px(30); anchors.verticalCenter: parent.verticalCenter }
                Repeater {
                    model: root.pages
                    Rectangle {
                        required property string modelData
                        readonly property bool here: modelData === root.page
                        width: tabText.implicitWidth + Theme.px(36)
                        height: Theme.px(44)
                        radius: height / 2
                        color: here ? "#3a1714" : "#d0100c0b"
                        border.color: here ? Theme.gold : Theme.line
                        border.width: Theme.px(2)
                        Text {
                            id: tabText
                            anchors.centerIn: parent
                            text: root.pageTitle(parent.modelData)
                            color: parent.here ? Theme.goldLight : Theme.dim
                            font.family: Theme.font
                            font.pixelSize: Theme.px(20)
                            font.weight: Font.Bold
                            font.letterSpacing: Theme.px(2)
                        }
                        Hit {
                            anchors.fill: parent
                            onClicked: root.page = parent.modelData
                        }
                    }
                }
                ButtonGlyph { action: "tabRight"; size: Theme.px(30); anchors.verticalCenter: parent.verticalCenter }
            }
            Item {
                id: content
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: tabs.bottom
                anchors.bottom: parent.bottom
                anchors.margins: Theme.px(16)
                anchors.topMargin: Theme.px(10)
                clip: true

                // PLAYERS
                Grid {
                    visible: root.page === "players"
                    anchors.fill: parent
                    columns: root.tour.players.length > 8 ? 2 : 1
                    columnSpacing: Theme.px(14)
                    rowSpacing: Theme.px(6)
                    Repeater {
                        model: root.tour.players
                        Rectangle {
                            required property var modelData
                            width: (content.width - (parent.columns - 1) * Theme.px(14)) / parent.columns
                            height: Theme.px(parent.columns === 2 ? 52 : 54)
                            radius: Theme.px(8)
                            color: modelData.me ? "#2a1714" : "#1a1412"
                            border.color: modelData.me ? Theme.goldDeep : Theme.line
                            Row {
                                anchors.left: parent.left
                                anchors.leftMargin: Theme.px(18)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: Theme.px(14)
                                Text {
                                    text: modelData.name.toUpperCase() + (modelData.host ? "  ♛" : "") + (modelData.me ? "  (YOU)" : "")
                                    color: Theme.text
                                    font.family: Theme.font
                                    font.pixelSize: Theme.px(24)
                                    font.weight: Font.Bold
                                    font.letterSpacing: Theme.px(2)
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    visible: root.tour.players.length <= 8
                                    text: (modelData.title || "").toUpperCase() + (modelData.ping >= 0 ? "   ·   PING " + modelData.ping + " MS" : "")
                                    color: Theme.dim
                                    font.family: Theme.font
                                    font.pixelSize: Theme.px(16)
                                    font.weight: Font.DemiBold
                                }
                            }
                            Text {
                                anchors.right: parent.right
                                anchors.rightMargin: Theme.px(18)
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.status
                                color: modelData.tone === "gold" ? Theme.gold : modelData.tone === "good" ? Theme.good
                                     : modelData.tone === "bad" ? Theme.bad : modelData.tone === "text" ? Theme.text : Theme.faint
                                font.family: Theme.font
                                font.pixelSize: Theme.px(20)
                                font.weight: Font.Black
                                font.letterSpacing: Theme.px(2)
                            }
                        }
                    }
                }

                // BRACKET, LOSERS
                TournamentBracket {
                    visible: root.page === "bracket" || root.page === "losers"
                    anchors.fill: parent
                    rounds: root.page === "losers" ? root.bracketRounds("losers") : root.bracketRounds("winners")
                }

                // RESULTS: the winner and the places
                Item {
                    visible: root.page === "results"
                    anchors.fill: parent
                    Column {
                        id: champ
                        anchors.left: parent.left
                        anchors.leftMargin: Theme.px(20)
                        anchors.verticalCenter: parent.verticalCenter
                        width: Theme.px(470)
                        spacing: Theme.px(8)
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: "CHAMPION"
                            color: Theme.dim
                            font.family: Theme.font
                            font.pixelSize: Theme.px(22)
                            font.weight: Font.Bold
                            font.letterSpacing: Theme.px(6)
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: "♛"
                            color: Theme.gold
                            font.pixelSize: Theme.px(120)
                            font.family: "Segoe UI Symbol"
                        }
                        GoldText {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: (root.tour.champion || "-").toUpperCase()
                            pixelSize: Theme.px(root.tour.champion.length > 11 ? 44 : 60)
                            weight: Font.Black
                            spacing: Theme.px(4)
                        }
                    }
                    Grid {
                        anchors.left: champ.right
                        anchors.leftMargin: Theme.px(30)
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        columns: root.tour.results.length > 8 ? 2 : 1
                        columnSpacing: Theme.px(12)
                        rowSpacing: Theme.px(5)
                        flow: Grid.TopToBottom
                        Repeater {
                            model: root.tour.results
                            Rectangle {
                                required property var modelData
                                width: (parent.width - (parent.columns - 1) * Theme.px(12)) / parent.columns
                                height: Theme.px(modelData.place <= 3 ? 56 : 46)
                                radius: Theme.px(7)
                                color: modelData.me ? "#2a1714" : "#1a1412"
                                border.color: modelData.place === 1 ? Theme.gold : modelData.me ? Theme.goldDeep : Theme.line
                                border.width: modelData.place === 1 ? Theme.px(2) : Theme.px(1)
                                Text {
                                    anchors.left: parent.left
                                    anchors.leftMargin: Theme.px(16)
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: Theme.px(70)
                                    text: online.tournaments.placeLabel(modelData.place)
                                    color: modelData.place === 1 ? Theme.gold : modelData.place <= 3 ? Theme.goldLight : Theme.dim
                                    font.family: Theme.font
                                    font.pixelSize: Theme.px(modelData.place <= 3 ? 26 : 20)
                                    font.weight: Font.Black
                                }
                                Text {
                                    anchors.left: parent.left
                                    anchors.leftMargin: Theme.px(92)
                                    anchors.right: parent.right
                                    anchors.rightMargin: Theme.px(12)
                                    anchors.verticalCenter: parent.verticalCenter
                                    elide: Text.ElideRight
                                    text: modelData.name.toUpperCase() + (modelData.me ? "  (YOU)" : "")
                                    color: modelData.place === 1 ? Theme.goldLight : Theme.text
                                    font.family: Theme.font
                                    font.pixelSize: Theme.px(modelData.place <= 3 ? 26 : 20)
                                    font.weight: Font.Bold
                                    font.letterSpacing: Theme.px(2)
                                }
                            }
                        }
                    }
                }
            }
            // leave? once it is under way, leaving forfeits
            Rectangle {
                visible: root.confirmLeave
                anchors.fill: parent
                color: "#e8000000"
                MouseBack { modal: true }
                Column {
                    anchors.centerIn: parent
                    spacing: Theme.px(26)
                    GoldText {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "LEAVE THE TOURNAMENT?"
                        pixelSize: Theme.px(46)
                        weight: Font.Black
                        spacing: Theme.px(4)
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "YOU FORFEIT YOUR MATCHES AND ARE OUT OF IT."
                        color: Theme.text
                        font.family: Theme.font
                        font.pixelSize: Theme.px(22)
                        font.weight: Font.DemiBold
                        font.letterSpacing: Theme.px(2)
                    }
                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: Theme.px(24)
                        ModeButton {
                            label: "LEAVE"
                            current: root.confirmIndex === 0
                            onHovered: root.confirmIndex = 0
                            onClicked: { root.confirmIndex = 0; root.nav("accept") }
                        }
                        ModeButton {
                            label: "STAY"
                            current: root.confirmIndex === 1
                            onHovered: root.confirmIndex = 1
                            onClicked: { root.confirmIndex = 1; root.nav("accept") }
                        }
                    }
                }
            }
        }

        // chat
        Rectangle {
            width: Theme.px(470)
            height: Theme.px(640)
            radius: Theme.px(12)
            color: "#e0110d0c"
            border.color: Theme.line
            clip: true
            Text {
                id: chatTitle
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.margins: Theme.px(24)
                text: "CHAT"
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(20)
                font.weight: Font.Bold
                font.letterSpacing: Theme.px(3)
            }
            Column {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: Theme.px(24)
                spacing: Theme.px(6)
                Repeater {
                    model: root.tour.chat.slice(-14)
                    Text {
                        required property var modelData
                        width: parent.width
                        wrapMode: Text.WordWrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                        // other players' words are plain text, never markup
                        text: modelData.from === ""
                              ? "<font color='" + Theme.dim + "'>-- " + root.esc(modelData.text) + "</font>"
                              : "<font color='" + (modelData.from === online.account ? Theme.gold : Theme.goldLight) + "'><b>" +
                                root.esc(modelData.from) + "</b></font>  " + root.esc(modelData.text)
                        textFormat: Text.StyledText
                        color: Theme.text
                        font.family: Theme.font
                        font.pixelSize: Theme.px(18)
                    }
                }
            }
        }
    }

    function esc(x) { return String(x).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") }

    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.px(100)
        spacing: Theme.px(24)
        Repeater {
            model: root.buttons
            ModeButton {
                required property string modelData
                required property int index
                label: modelData
                current: index === root.index && !root.confirmLeave
                onHovered: if (!root.confirmLeave) root.index = index
                onClicked: { if (root.confirmLeave) return; root.index = index; root.nav("accept") }
                locked: modelData === "START" && !root.tour.canStart
            }
        }
    }
}
