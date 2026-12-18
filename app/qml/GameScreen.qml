import QtQuick
import QtQuick.Controls
import MKArcade.Native

// A game being played, in the game's own window (GameWindow.qml): the picture in the arcade monitor's shape, a pause
// menu (BACK / VIEW or Esc), and online the connection's state and ping. Training's pause menu has its options (the
// training object, Training.h), and its fighter select says whose fighter is picked. A lobby match being watched
// (emu.watching) plays here too: the WATCHING banner, how far a late viewer has caught up, and a pause menu to stop
// watching; nothing pressed goes into it.
Item {
    id: root
    property var app
    property string set
    property string mode: "arcade"
    property bool windowActive: false  // the game's window is the one the player is in
    property real unit: 1              // the window's pixels to one of this screen's units (GameWindow's scale)
    property bool menuOpen: false
    property int menuIndex: 0
    property string endReason: ""
    // net: Direct Connect; link: a match the server set up (it goes back to its screen by itself once over)
    readonly property bool link: mode === "link"
    readonly property bool net: mode === "net" || link
    readonly property bool watching: link && emu.watching
    readonly property bool linkOver: link && !emu.linkActive && endReason === ""
    // a watch waits for the players' games to start; then it plays, perhaps catching up first (undrawn)
    readonly property bool waiting: net && endReason === "" && !linkOver &&
        (watching ? emu.netStatus === "Loading the match" || emu.netStatus === "Waiting for the players"
                  : emu.netStatus !== "Online")
    readonly property bool catchingUp: watching && emu.netStatus === "Catching up" && endReason === "" && !linkOver
    readonly property bool isTraining: mode === "training"
    readonly property bool hasRun: set.indexOf("mk3") === 0 || set.indexOf("umk3") === 0
    // a Ranked or Kasual search runs while a local game plays (SearchOverlay): its match found pauses the game, and so
    // does a lobby invite (the card has the buttons then)
    readonly property bool matchUp: !net && search.cardUp
    readonly property var searchItems: !net && search.searching
        ? [{id: "cancelSearch", label: "CANCEL SEARCH", help: "Stop looking for an opponent. The game goes on."}] : []
    // each: what choose does, its words, and for Training's options how they stand and a line about them
    readonly property var menuItems: watching ? [{id: "resume", label: "RESUME"}, {id: "leave", label: "STOP WATCHING"}]
                                                    .concat(online.lobby.id ? [{id: "lobby", label: "LEAVE THE LOBBY"}] : [])
        : net ? [{id: "resume", label: "RESUME"}, {id: "leave", label: "LEAVE MATCH"}]
        : !isTraining ? [{id: "resume", label: "RESUME"}, {id: "restart", label: "RESTART"}].concat(searchItems)
                        .concat([{id: "leave", label: "QUIT TO MENU"}])
        : [{id: "resume", label: "RESUME"},
           {id: "health", label: "HEALTH REFILL", value: training.health ? "ON" : "OFF",
            help: "Both health bars stay full, so the round never ends."},
           {id: "timer", label: "TIMER FREEZE", value: training.health ? "ON (LOCKED)" : training.timer ? "ON" : "OFF",
            help: training.health ? "Always on with Health Refill: a time-up with both bars full would end the game."
                                  : "The round clock stands still."}]
          .concat(hasRun ? [{id: "run", label: "RUN METER REFILL", value: training.run ? "ON" : "OFF",
                             help: "Both run meters stay full."}] : [])
          .concat([
           {id: "dummy", label: "DUMMY", value: "‹ " + training.dummyNames[training.dummy] + " ›",
            help: training.dummy === 5 ? "A second controller plays the dummy."
                : training.dummy === 6 ? "The dummy repeats what you recorded."
                : "What the dummy does in a fight. Left and right change it."},
           {id: "record", label: training.status !== "" ? "STOP RECORDING" : "RECORD THE DUMMY",
            help: "You play the dummy for up to 10 seconds; then it repeats that. Pause to stop sooner."},
           {id: "side", label: "SWITCH SIDES", value: "YOU: PLAYER " + (training.side + 1),
            help: "Play the other fighter, to train from the right. Holding START does it too."},
           {id: "select", label: "BACK TO FIGHTER SELECT",
            help: "Pick your fighter, then the dummy's; the next fight is on another stage."}])
          .concat(searchItems).concat([{id: "leave", label: "QUIT TO MENU"}])
    onMenuItemsChanged: menuIndex = Math.max(0, Math.min(menuIndex, menuItems.length - 1))
    readonly property var prompts: []

    // the controllers and keys play the game while its window is the one in front (online: always, the launcher
    // leaves them alone then), its menu is closed and no end screen shows; otherwise they steer its menus
    // (a watched match takes nothing from them: its buttons are this screen's, for its pause menu and the rating)
    function syncInput() { input.gameMode = (windowActive || net) && !menuOpen && endReason === "" && !watching && !matchUp }
    onMenuOpenChanged: { if (!net) emu.setPaused(menuOpen || matchUp); syncInput() }
    onMatchUpChanged: { if (!net) emu.setPaused(menuOpen || matchUp); syncInput() }
    onWindowActiveChanged: syncInput()
    onWatchingChanged: syncInput()
    Component.onCompleted: { if (matchUp) emu.setPaused(true); syncInput() }
    Component.onDestruction: input.gameMode = false
    // the player went to another window: a local game pauses (the CPU must not play on); online cannot pause
    function focusLost() {
        if (net || endReason !== "" || menuOpen || matchUp) return
        menuOpen = true
        menuIndex = 0
    }
    // the window's X or Alt+F4: a local game quits to the menu; online, the pause menu opens, so its LEAVE MATCH asks
    function closeRequested() {
        if (watching && endReason === "") { leave(); return }  // only watching: nothing to ask
        if (net && endReason === "" && !linkOver) {
            if (!menuOpen) { menuOpen = true; menuIndex = 0 }
            return
        }
        app.leaveGame()
    }

    function pauseRequested() {
        if (endReason !== "" || matchUp) return  // (a match found: its card has the buttons)
        // Training: a recording under way ends here, and the menu stays closed
        if (isTraining && !menuOpen && training.status !== "") { training.record(); return }
        menuOpen = !menuOpen
        menuIndex = 0
    }
    // leaving a server's match: in a lobby, not ready for its next one (Online Practice's would start by itself). A
    // watched one stops here (the lobby's next match comes again)
    function leave() {
        if (watching) { online.stopWatching(); app.leaveGame(); return }
        if (link) online.standDown()
        app.leaveGame()
    }
    function choose(i) {
        const item = menuItems[i].id
        if (item === "resume") menuOpen = false
        else if (item === "restart") { menuOpen = false; emu.restart() }
        else if (item === "leave") leave()
        else if (item === "lobby") { online.leaveLobby(); app.leaveGame() }
        else if (item === "select") { menuOpen = false; training.backToSelect() }
        else if (item === "record") { menuOpen = false; training.record() }
        else if (item === "cancelSearch") { menuOpen = false; online.cancelSearch() }
        else change(item, 1)
    }
    // Training's options: accept and right go on to the next, left back
    function change(item, step) {
        if (item === "health") training.health = !training.health
        else if (item === "timer") { if (!training.health) training.timer = !training.timer }
        else if (item === "run") training.run = !training.run
        else if (item === "dummy") training.stepDummy(step)
        else if (item === "side") training.switchSides()
    }
    function nav(a) {
        if (!net && search.nav(a)) return     // a match found over a local game: its card's
        if (!menuOpen && rate.nav(a)) return  // King of the Hill: the watched win's rating, while it is open
        if (endReason !== "") { if (a === "accept" || a === "back" || a === "start") app.leaveGame(); return }
        if (waiting && a === "back") { leave(); return }
        // watching: any button opens the pause menu (nothing goes into the match)
        if (watching && !menuOpen) {
            if (a === "back" || a === "start" || a === "accept") { menuOpen = true; menuIndex = 0 }
            return
        }
        if (!menuOpen) return
        if (a === "up") menuIndex = (menuIndex + menuItems.length - 1) % menuItems.length
        else if (a === "down") menuIndex = (menuIndex + 1) % menuItems.length
        else if (a === "accept") choose(menuIndex)
        else if ((a === "left" || a === "right") && menuItems[menuIndex].value !== undefined)
            change(menuItems[menuIndex].id, a === "left" ? -1 : 1)
        else if (a === "back" || a === "start") menuOpen = false
    }
    Connections {
        target: emu
        function onEnded(reason) {
            root.endReason = reason
            root.menuOpen = false
            input.gameMode = false
        }
    }

    Rectangle { anchors.fill: parent; color: "black" }

    GameView {
        id: view
        objectName: "gameView"   // --latency-test finds it
        session: emu
        filtered: appSettings.smooth
        readonly property real aspect: appSettings.scaleMode === "stretch" ? root.width / root.height
                                     : appSettings.scaleMode === "pixel" ? sourceWidth / sourceHeight : 4 / 3
        // whole times the game's pixels, counted in the window's own pixels (root's units are unit of them)
        readonly property int whole: Math.max(1, Math.floor(Math.min(root.width * root.unit / sourceWidth,
                                                                     root.height * root.unit / sourceHeight)))
        width: appSettings.scaleMode === "pixel" ? sourceWidth * whole / root.unit : Math.min(root.width, root.height * aspect)
        height: appSettings.scaleMode === "pixel" ? sourceHeight * whole / root.unit : width / aspect
        anchors.centerIn: parent
    }

    // the first seconds of a local game: how to join
    Rectangle {
        id: hint
        visible: !root.net && opacity > 0
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.px(60)
        width: hintRow.implicitWidth + Theme.px(48)
        height: Theme.px(60)
        radius: Theme.px(8)
        color: "#d8100c0b"
        border.color: Theme.gold
        Row {
            id: hintRow
            anchors.centerIn: parent
            spacing: Theme.px(12)
            ButtonGlyph { action: "start"; size: Theme.px(32); anchors.verticalCenter: parent.verticalCenter }
            Text {
                text: root.isTraining ? "HOLD TO SWITCH SIDES" : root.mode === "versus" ? "BOTH PLAYERS: PRESS START TO JOIN"
                                                                                      : "PRESS START TO PLAY"
                color: Theme.text
                font.family: Theme.font
                font.pixelSize: Theme.px(22)
                font.weight: Font.Bold
                font.letterSpacing: Theme.px(2)
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                text: root.isTraining ? "·   TRAINING MENU" : "·   PAUSE"
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(20)
                font.weight: Font.DemiBold
                anchors.verticalCenter: parent.verticalCenter
            }
            ButtonGlyph { action: "pause"; size: Theme.px(32); anchors.verticalCenter: parent.verticalCenter }
        }
        SequentialAnimation on opacity {
            running: true
            PauseAnimation { duration: 7000 }
            NumberAnimation { to: 0; duration: 800 }
        }
    }

    // Training's fighter select: whose fighter the controller picks now (the player's own, then the dummy's), over
    // that player's side of the screen, and the games' random select (MK1 has none)
    Rectangle {
        id: pickHint
        readonly property bool yours: training.picking === 1
        readonly property int player: yours ? training.side : 1 - training.side
        visible: root.isTraining && training.picking !== 0 && !root.menuOpen && root.endReason === ""
        anchors.top: parent.top
        anchors.topMargin: Theme.px(16)
        x: player === 0 ? Theme.px(24) : parent.width - width - Theme.px(24)
        width: pickRow.implicitWidth + Theme.px(36)
        height: Theme.px(52)
        radius: Theme.px(8)
        color: "#e0100c0b"
        border.color: Theme.gold
        border.width: Theme.px(2)
        Row {
            id: pickRow
            anchors.centerIn: parent
            spacing: Theme.px(12)
            Text {
                text: "PLAYER " + (pickHint.player + 1)
                color: Theme.gold
                font.family: Theme.font
                font.pixelSize: Theme.px(20)
                font.weight: Font.Bold
                font.letterSpacing: Theme.px(2)
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                text: pickHint.yours ? "PICK YOUR FIGHTER" : "PICK THE DUMMY'S FIGHTER"
                color: Theme.text
                font.family: Theme.font
                font.pixelSize: Theme.px(22)
                font.weight: Font.Black
                font.letterSpacing: Theme.px(2)
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                visible: root.set !== "mk"
                text: "·   UP +"
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(18)
                font.weight: Font.DemiBold
                anchors.verticalCenter: parent.verticalCenter
            }
            ButtonGlyph {
                visible: root.set !== "mk"
                action: "start"
                size: Theme.px(28)
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                visible: root.set !== "mk"
                text: "RANDOM"
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(18)
                font.weight: Font.DemiBold
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }

    // Training: what is going on (the dummy being recorded)
    Rectangle {
        visible: root.isTraining && training.status !== "" && !root.menuOpen
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: Theme.px(18)
        width: statusText.implicitWidth + Theme.px(30)
        height: Theme.px(36)
        radius: Theme.px(5)
        color: "#c0000000"
        border.color: Theme.bad
        Text {
            id: statusText
            anchors.centerIn: parent
            text: "●  " + training.status
            color: Theme.text
            font.family: Theme.font
            font.pixelSize: Theme.px(17)
            font.weight: Font.Bold
            font.letterSpacing: Theme.px(2)
        }
    }

    // a server's match: who plays whom (watched: WATCHING before the names)
    Rectangle {
        visible: root.link && emu.linkNames !== "" && !root.waiting
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: Theme.px(18)
        width: namesRow.implicitWidth + Theme.px(30)
        height: Theme.px(36)
        radius: Theme.px(5)
        color: "#a0000000"
        border.color: root.watching ? Theme.gold : "transparent"
        Row {
            id: namesRow
            anchors.centerIn: parent
            spacing: Theme.px(12)
            Text {
                visible: root.watching
                text: "●  WATCHING"
                color: Theme.bad
                font.family: Theme.font
                font.pixelSize: Theme.px(17)
                font.weight: Font.Black
                font.letterSpacing: Theme.px(2)
            }
            Text {
                visible: root.watching
                text: "·"
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(17)
                font.weight: Font.Bold
            }
            Text {
                id: namesText
                text: emu.linkNames.toUpperCase()
                color: Theme.goldLight
                font.family: Theme.font
                font.pixelSize: Theme.px(17)
                font.weight: Font.Bold
                font.letterSpacing: Theme.px(2)
            }
        }
    }
    // a server's match whose game has stopped after its result: the screen goes once the server has it
    Rectangle {
        visible: root.linkOver
        anchors.centerIn: parent
        width: overText.implicitWidth + Theme.px(60)
        height: Theme.px(80)
        radius: Theme.px(8)
        color: "#d0000000"
        border.color: Theme.gold
        GoldText {
            id: overText
            anchors.centerIn: parent
            text: "MATCH OVER"
            pixelSize: Theme.px(44)
            weight: Font.Black
            spacing: Theme.px(4)
        }
    }

    // online: connection state and ping (a watched match has neither: it comes through the server)
    Rectangle {
        visible: root.net && !root.waiting && !root.watching
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: Theme.px(18)
        width: netText.implicitWidth + Theme.px(26)
        height: Theme.px(36)
        radius: Theme.px(5)
        color: "#a0000000"
        Text {
            id: netText
            anchors.centerIn: parent
            text: "PING " + emu.netPing + " MS   ·   ROLLBACK " + emu.netRollback
            color: emu.netPing > 120 ? Theme.bad : Theme.dim
            font.family: Theme.font
            font.pixelSize: Theme.px(16)
            font.weight: Font.DemiBold
            font.letterSpacing: Theme.px(1)
        }
    }

    // online: waiting for the other player
    Rectangle {
        anchors.fill: parent
        visible: root.waiting
        color: "#c8000000"
        Column {
            anchors.centerIn: parent
            spacing: Theme.px(22)
            GoldText {
                anchors.horizontalCenter: parent.horizontalCenter
                text: emu.netStatus === "Loading the match" ? "LOADING THE MATCH"
                    : root.watching ? "WAITING FOR THE PLAYERS" : "WAITING FOR THE OTHER PLAYER"
                pixelSize: Theme.px(52)
                weight: Font.Black
                spacing: Theme.px(4)
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: root.watching ? "WATCHING  ·  " + emu.linkNames.toUpperCase()
                    : root.link ? emu.linkNames.toUpperCase() : (emu.netStatus || "Connecting").toUpperCase()
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(24)
                font.weight: Font.DemiBold
                font.letterSpacing: Theme.px(3)
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: Theme.px(10)
                ButtonGlyph { action: "back"; size: Theme.px(32) }
                Text {
                    text: root.watching ? "STOP WATCHING" : "CANCEL"
                    color: Theme.text
                    font.family: Theme.font
                    font.pixelSize: Theme.px(20)
                    font.weight: Font.Bold
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        }
    }

    // a late viewer: the match so far runs unseen and at full speed until it is where the players are
    Rectangle {
        anchors.fill: parent
        visible: root.catchingUp && !root.menuOpen
        color: "#e0000000"
        Column {
            anchors.centerIn: parent
            spacing: Theme.px(22)
            GoldText {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "CATCHING UP WITH THE MATCH"
                pixelSize: Theme.px(48)
                weight: Font.Black
                spacing: Theme.px(4)
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "WATCHING  ·  " + emu.linkNames.toUpperCase()
                color: Theme.dim
                font.family: Theme.font
                font.pixelSize: Theme.px(24)
                font.weight: Font.DemiBold
                font.letterSpacing: Theme.px(3)
            }
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: Theme.px(560)
                height: Theme.px(14)
                radius: height / 2
                color: "#40ffffff"
                Rectangle {
                    width: parent.width * Math.max(0, Math.min(100, emu.catchUp)) / 100
                    height: parent.height
                    radius: height / 2
                    color: Theme.gold
                    Behavior on width { NumberAnimation { duration: 120 } }
                }
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: (emu.catchUp >= 0 ? emu.catchUp : 0) + "%"
                color: Theme.text
                font.family: Theme.font
                font.pixelSize: Theme.px(22)
                font.weight: Font.Bold
            }
        }
    }

    // the pause menu
    Rectangle {
        anchors.fill: parent
        visible: root.menuOpen
        color: "#b8000000"
        // the mouse: a right click is B (closes the menu), the wheel moves in it; the rest stays out of the game's way
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            hoverEnabled: true
            onPressed: (m) => { if (m.button === Qt.RightButton) root.nav("back") }
            onWheel: (w) => { if (w.angleDelta.y !== 0) root.nav(w.angleDelta.y > 0 ? "up" : "down"); w.accepted = true }
        }
        Rectangle {
            anchors.centerIn: parent
            width: Theme.px(root.isTraining ? 700 : 560)
            height: menuCol.implicitHeight + Theme.px(root.isTraining ? 48 : 70)
            radius: Theme.px(12)
            color: Theme.panel
            border.color: Theme.gold
            border.width: Theme.px(2)
            Column {
                id: menuCol
                anchors.centerIn: parent
                spacing: Theme.px(root.isTraining ? 7 : 12)
                GoldText {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: root.watching ? "WATCHING" : root.net ? "ONLINE MATCH" : root.isTraining ? "TRAINING" : "PAUSED"
                    pixelSize: Theme.px(root.isTraining ? 40 : 50)
                    weight: Font.Black
                    spacing: Theme.px(6)
                }
                Item { width: 1; height: Theme.px(root.isTraining ? 2 : 8) }
                Repeater {
                    model: root.menuItems
                    ModeButton {
                        required property var modelData
                        required property int index
                        anchors.horizontalCenter: parent ? parent.horizontalCenter : undefined
                        width: Theme.px(root.isTraining ? 600 : 420)
                        label: modelData.label + (modelData.value !== undefined ? ":   " + modelData.value : "")
                        current: index === root.menuIndex
                        onHovered: root.menuIndex = index
                        onClicked: { root.menuIndex = index; root.nav("accept") }
                    }
                }
                // Training: a line about the option under the cursor
                Text {
                    visible: root.isTraining
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Theme.px(620)
                    height: Theme.px(46)
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: (root.menuItems[root.menuIndex] && root.menuItems[root.menuIndex].help) || ""
                    color: Theme.dim
                    font.family: Theme.font
                    font.pixelSize: Theme.px(17)
                }
            }
        }
    }

    // a Ranked or Kasual search over a local game: SEARCHING and how to cancel, then MATCH FOUND (SearchOverlay.qml)
    SearchOverlay { id: search; visible: !root.net }

    // King of the Hill: the spectators rate the win they just watched (a few seconds)
    RatePanel {
        id: rate
        visible: open && !root.menuOpen
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.px(70)
    }

    // the game stopped by itself: an error, or the other player left
    Rectangle {
        anchors.fill: parent
        visible: root.endReason !== ""
        color: "#d0000000"
        Column {
            anchors.centerIn: parent
            spacing: Theme.px(24)
            GoldText {
                anchors.horizontalCenter: parent.horizontalCenter
                text: root.net ? "MATCH OVER" : "THE GAME STOPPED"
                pixelSize: Theme.px(56)
                weight: Font.Black
                spacing: Theme.px(4)
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(root.width * 0.7, implicitWidth)
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignHCenter
                text: root.endReason
                color: Theme.text
                font.family: Theme.font
                font.pixelSize: Theme.px(26)
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: Theme.px(10)
                ButtonGlyph { action: "accept"; size: Theme.px(32) }
                Text {
                    text: "BACK TO THE MENU"
                    color: Theme.text
                    font.family: Theme.font
                    font.pixelSize: Theme.px(20)
                    font.weight: Font.Bold
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        }
    }
}
