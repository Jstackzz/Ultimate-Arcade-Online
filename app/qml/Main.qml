import QtQuick
import QtQuick.Controls
import QtQuick.Window
import MKArcade.Native

// The launcher's window: the backdrop, a stack of screens driven by the controller (or keyboard), and the overlays
// (on-screen keyboard, toasts, quit). Screens implement nav(action) and list their button prompts.
// The menus are in a window, as the MK3D launcher is (or full screen: Settings, DISPLAY). A game is not in it: it is
// played in a program of its own, UltimateArcadeGame.exe (GameHost.h, its window GameMain.qml: full screen on this
// window's monitor or in a window, as the games' setting has it), and the launcher stays there to be switched to
// (Alt+Tab) while the game runs. The controllers are the game's while it is open, except while this window is the one
// in front and the game is a local one (paused, as it is when left): then they steer these menus again.
Window {
    id: win
    // where the menus' window opens: its place and size from last time while that is on a screen, else centred on
    // the main screen (Settings::windowPlace)
    readonly property rect place: appSettings.windowPlace(minimumWidth, minimumHeight)
    x: place.x
    y: place.y
    width: place.width
    height: place.height
    minimumWidth: 960
    minimumHeight: 540
    title: "Ultimate Arcade Online"
    color: Theme.bg

    property int artRevision: 0
    property string wantPreview: ""
    property bool quitting: false
    property bool askedForAccount: false  // this run's PRESS START asked a new PC for an account already
    readonly property bool gameOpen: gameHost.open  // the game's window is up
    // a game is on in it: not between the matches of an online series (its screen, REMATCH or LEAVE: AfterMatch.qml),
    // where a game starts in the same window
    readonly property bool gamePlaying: gameOpen && gameHost.mode !== "after"
    // the controllers: these menus' unless a game has them (InputHub's controllersOn; the game's process has its own)
    Binding { target: input; property: "controllersOn"; value: !win.gameOpen || (win.active && gameHost.local) }
    Binding { target: input; property: "inFrontOnly"; value: win.gameOpen }  // and only while it is the one in front

    Binding { target: Theme; property: "s"; value: Math.min(win.width / 1920, win.height / 1080) }

    // --- the display: the menus' setting (a window by default). The game's window has the games' own
    readonly property bool fullScreen: appSettings.menusFullscreen
    onFullScreenChanged: showDisplay()
    // the menus' window was maximized: so it comes back after full screen
    property bool launcherMaximized: appSettings.windowMaximized()
    function showDisplay() {
        const now = visibility
        if (fullScreen) {
            if (now === Window.Windowed || now === Window.Maximized) launcherMaximized = now === Window.Maximized
            if (now !== Window.FullScreen) visibility = Window.FullScreen
        } else if (now === Window.Minimized) {
            visibility = Window.Minimized  // put away in full screen: it comes back as the menus' window
        } else if (now !== Window.Windowed && now !== Window.Maximized) {
            visibility = launcherMaximized ? Window.Maximized : Window.Windowed
        }
    }
    Component.onCompleted: showDisplay()  // the window shows here (hidden until then): as the settings have it
    // F11 or Alt+Enter: full screen or a window for the menus (the game's window has its own)
    function toggleFullScreen() { appSettings.menusFullscreen = !appSettings.menusFullscreen }
    // in front again, as when a game is over or the "back to the launcher" of Alt+Tab
    function comeForward() {
        if (visibility === Window.Minimized)
            visibility = fullScreen ? Window.FullScreen : launcherMaximized ? Window.Maximized : Window.Windowed
        raise()
        requestActivate()
    }
    // the menus' window as the player leaves it, kept for the next run once it stands still (a move comes in many
    // steps, and maximizing gives the new size before the new state): its place and size as a plain window, and
    // whether it is maximized; nothing while it is full screen or minimized
    function keepPlace() {
        if (visibility === Window.Windowed) appSettings.keepWindow(Qt.rect(x, y, width, height), false)
        else if (visibility === Window.Maximized) appSettings.keepWindow(Qt.rect(0, 0, 0, 0), true)
    }
    Timer { id: placeTimer; interval: 600; onTriggered: win.keepPlace() }
    onXChanged: placeTimer.restart()
    onYChanged: placeTimer.restart()
    onWidthChanged: placeTimer.restart()
    onHeightChanged: placeTimer.restart()
    onVisibilityChanged: placeTimer.restart()
    onClosing: { keepPlace(); gameHost.close() }  // closing the launcher ends the app, and a game with it
    Connections {
        target: Qt.application
        function onAboutToQuit() { if (win.visible) win.keepPlace() }
    }

    // --- navigation helpers for the screens
    function push(name, props) {
        const comp = {settings: settingsComp, online: onlineComp, direct: directComp, signin: signInComp,
                      match: matchComp, lobbies: lobbiesComp, lobby: lobbyComp, board: boardComp,
                      players: playersComp, invite: inviteComp, tournaments: tournamentsComp,
                      tournament: tournamentRoomComp}[name]
        props.app = win
        stack.push(comp, props)
    }
    function pop() {
        if (stack.depth > 1) stack.pop()
    }
    // this screen gives way to another (sign-in to what it was for)
    function replace(name, props) {
        const comp = {home: homeComp, match: matchComp, lobbies: lobbiesComp, lobby: lobbyComp, board: boardComp,
                      players: playersComp, tournaments: tournamentsComp}[name]
        props.app = win
        stack.replace(comp, props)
    }
    function goHome() { stack.push(homeComp, {app: win}) }
    // PRESS START. On a PC that never signed in, the account screen comes first, once a run, while the server is
    // there (as the MK3D launcher opens its account window): make one or sign in, or "later"; then the home screen
    function leaveTitle() {
        if (!askedForAccount && online.newHere && online.state !== "offline") {
            askedForAccount = true
            push("signin", {next: "home", nextProps: {}, welcome: true})
        } else {
            goHome()
        }
    }
    function toast(t) { toastItem.show(t) }
    // options: {keepCase: true} for names, {keepCase: true, secret: true} for passwords
    function keyboard(title, text, digits, max, done, options) { osk.open(title, text, digits, max, done, options) }
    function confirmQuit() { quitting = true; quitIndex = 1 }
    function preview(set) {
        wantPreview = set
        previewTimer.restart()
    }
    // a game opens in the game's own program and window; one game at a time, so a second start brings the running
    // game's window forward instead. The screens' preview stops meanwhile
    function startGame(set, mode) {
        if (gamePlaying) { gameHost.bringForward(); return }
        previewTimer.stop()
        if (emu.mode === "preview") emu.stop()
        gameHost.play(set, mode)
    }
    function startNetGame(set, side, port, peer, delay) {
        if (gamePlaying) { gameHost.bringForward(); return }
        previewTimer.stop()
        if (emu.mode === "preview") emu.stop()
        gameHost.playNet(set, side, port, peer, delay)
    }
    // the game is over (its window went): the launcher is in front, and its screens' preview comes back
    function closeGame() {
        comeForward()
        previewTimer.restart()
    }
    // the game ends from here (a lobby's match takes its place): its window goes
    function leaveGame() { gameHost.close() }

    Timer {
        id: previewTimer
        interval: 380
        onTriggered: {
            if (win.gameOpen) return  // no previews while a game runs
            if (win.wantPreview === "") { if (emu.mode === "preview") emu.stop(); return }
            if (emu.mode === "preview" && emu.set === win.wantPreview) return
            emu.play(win.wantPreview, "preview")
        }
    }
    Connections {
        target: emu
        function onArtChanged(set) { win.artRevision++ }
    }
    // the game's program: an online match the server set up comes up in its window wherever the player is (that
    // program opens it), and goes once it is over; a game's window that went brings the launcher back
    Connections {
        target: gameHost
        function onLinkStarted(set) {
            previewTimer.stop()
            if (emu.mode === "preview") emu.stop()
            osk.close()
        }
        function onClosed() { win.closeGame() }
        function onCrashed(why) {
            win.toast(why)
            win.comeForward()
            previewTimer.restart()
        }
    }
    Connections {
        target: online
        function onNotice(text) { win.toast(text) }
    }
    Connections {
        target: input
        function onNav(a) {
            // what asks the player, in the order it wins the buttons: a match found, an invite, the quit question, an update
            if (found.visible) { osk.close(); win.quitting = false; found.nav(a); return }  // a match found beats all
            if (inviteCard.visible) { inviteCard.nav(a); return }
            if (osk.visible) { osk.nav(a); return }
            if (win.quitting) { win.quitNav(a); return }
            if (updatePrompt.visible) { updatePrompt.nav(a); return }
            if (stack.currentItem && stack.currentItem.nav) stack.currentItem.nav(a)
        }
    }
    // a match found: the card is in the game's window while one is open (a local game's Training), else here; whichever
    // it is, that window comes to the front, once for each match (not on a timer)
    Connections {
        target: online
        function onMatchFound() {
            if (win.gameOpen) {
                if (!gameHost.active) gameHost.bringForward()
            } else if (!win.active) {
                win.alert(0)
                win.comeForward()
            }
        }
    }
    onActiveChanged: if (!active) input.clearKeys()  // keys held as the focus went: their releases will not come here

    // the app ends: Qt asks every window to close first, and the game's window (which keeps its X for itself) lets
    // that one through
    property bool exiting: false
    function quitApp() { exiting = true; Qt.quit() }
    property int quitIndex: 1
    // the mouse wheel on a screen: its wheel(-1 up, 1 down) when it has one, else its up and down; sideways, left and right
    function wheelStep(dy, dx) {
        const s = stack.currentItem
        if (!s || osk.visible || quitting || found.visible || inviteCard.visible || updatePrompt.visible) return
        for (let i = Math.min(3, Math.abs(dy)); i > 0; i--) {
            if (s.wheel) s.wheel(dy > 0 ? -1 : 1)
            else s.nav(dy > 0 ? "up" : "down")
        }
        for (let i = Math.min(3, Math.abs(dx)); i > 0; i--) s.nav(dx > 0 ? "left" : "right")
    }
    function quitNav(a) {
        if (a === "left" || a === "right") quitIndex = 1 - quitIndex
        else if (a === "back") quitting = false
        else if (a === "accept" || a === "start") {
            if (quitIndex === 0) quitApp()
            else quitting = false
        }
    }

    Item {
        id: root
        anchors.fill: parent
        focus: true
        Keys.onPressed: (e) => {
            if (e.key === Qt.Key_F3) {  // a report of what the window shows, to the server (ReportSender.h)
                if (!e.isAutoRepeat) reports.report(win.wantPreview)
                e.accepted = true; return
            }
            if (e.key === Qt.Key_F11 || ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && (e.modifiers & Qt.AltModifier))) {
                win.toggleFullScreen(); e.accepted = true; return  // F11 or Alt+Enter
            }
            if (osk.visible && !input.gameMode && e.text.length > 0 && !/^[\s]$/.test(e.text) &&
                    e.key !== Qt.Key_Escape && e.key !== Qt.Key_Return && e.key !== Qt.Key_Enter) {
                osk.typed(e.text, e.key)
                e.accepted = true
                return
            }
            if (input.keyEvent(e.key, true, e.isAutoRepeat)) { e.accepted = true; return }
        }
        Keys.onReleased: (e) => {
            if (!e.isAutoRepeat && input.keyEvent(e.key, false, false)) e.accepted = true
        }

        Background {
            anchors.fill: parent
        }
        Backdrop {
            anchors.fill: parent
            active: !win.gameOpen
        }

        MouseBack { onStepped: (dy, dx) => win.wheelStep(dy, dx) }  // a right click is B, the wheel moves

        StackView {
            id: stack
            anchors.fill: parent
            focus: false
            initialItem: titleComp
            pushEnter: Transition {
                ParallelAnimation {
                    NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 260; easing.type: Easing.OutQuad }
                    NumberAnimation { property: "scale"; from: 1.04; to: 1; duration: 320; easing.type: Easing.OutCubic }
                }
            }
            pushExit: Transition {
                NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 200 }
            }
            popEnter: Transition {
                ParallelAnimation {
                    NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 260 }
                    NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: 300; easing.type: Easing.OutCubic }
                }
            }
            popExit: Transition {
                NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 180 }
            }
        }

        PromptBar {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            visible: !osk.visible
            onActivated: (action) => {  // a click on a hint is that button (B only cancels a remapping that waits for a press)
                if (!input.listening) input.nav(action)
                else if (action === "back") input.stopListening()
            }
            items: stack.currentItem && stack.currentItem.prompts ? stack.currentItem.prompts : []
        }

        // a game is running in its window: the way back to it (a click; or choose its mode again)
        Rectangle {
            visible: win.gameOpen
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: Theme.px(14)
            width: backText.implicitWidth + Theme.px(40)
            height: Theme.px(40)
            radius: Theme.px(6)
            color: "#e0100c0b"
            border.color: Theme.gold
            Text {
                id: backText
                anchors.centerIn: parent
                text: "GAME RUNNING  ·  BACK TO THE GAME"
                color: Theme.goldLight
                font.family: Theme.font
                font.pixelSize: Theme.px(17)
                font.weight: Font.Bold
                font.letterSpacing: Theme.px(2)
            }
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: gameHost.bringForward() }
        }

        UpdatePrompt { id: updatePrompt; app: win }  // a newer release on GitHub (Updater.h): A updates, B later
        TournamentLink { app: win; screens: stack }                     // brings a tournament's room up (TournamentLink.qml)
        Presence { screens: stack; gameWindow: gameWin }                // tells the server which game the player is in (PLAYERS ONLINE)
        SearchTraining { app: win; gameWindow: gameWin }                // a search opens its game's Training (Settings, ONLINE)
        Toast { id: toastItem }
        OnScreenKeyboard { id: osk; objectName: "osk" }  // the name: --shot's type: steps

        // quit?
        Rectangle {
            anchors.fill: parent
            visible: win.quitting
            color: "#c8000000"
            MouseBack { modal: true }
            Rectangle {
                anchors.centerIn: parent
                width: Theme.px(640)
                height: Theme.px(280)
                radius: Theme.px(12)
                color: Theme.panel
                border.color: Theme.gold
                border.width: Theme.px(2)
                Column {
                    anchors.centerIn: parent
                    spacing: Theme.px(34)
                    GoldText {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "QUIT TO WINDOWS?"
                        pixelSize: Theme.px(46)
                        weight: Font.Black
                        spacing: Theme.px(4)
                    }
                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: Theme.px(24)
                        ModeButton {
                            label: "QUIT"
                            current: win.quitIndex === 0
                            onHovered: win.quitIndex = 0
                            onClicked: { win.quitIndex = 0; win.quitNav("accept") }
                        }
                        ModeButton {
                            label: "STAY"
                            current: win.quitIndex === 1
                            onHovered: win.quitIndex = 1
                            onClicked: { win.quitIndex = 1; win.quitNav("accept") }
                        }
                    }
                }
            }
        }

        // over all of the above, the last on top (the buttons go in this order too: onNav)
        InviteCard { id: inviteCard; app: win }  // a lobby invite (PLAYERS ONLINE's): A joins, B declines
        // MATCH FOUND (ACCEPT / DECLINE): here while no game window is open; with one, its own card has it
        OpponentFound {
            id: found
            stage: win.gameOpen ? "" : online.matchStage
            found: online.found
            gameTitle: (library.game(online.searchGame) || {}).title || ""
            secondsLeft: online.acceptSeconds
            secondsTotal: online.found.accept_timeout || 20
            held: () => input.anyHeld()
            onAccepted: online.accept()
            onDeclined: online.declineAndSearchOn()   // the search goes on: only CANCEL SEARCH ends it
        }
    }

    Component { id: titleComp; TitleScreen { app: win } }
    Component { id: homeComp; HomeScreen {} }
    Component { id: onlineComp; OnlineScreen {} }
    Component { id: directComp; DirectScreen {} }
    Component { id: settingsComp; SettingsScreen {} }
    Component { id: signInComp; SignInScreen {} }
    Component { id: matchComp; MatchScreen { objectName: "match" } }  // match, lobby: the display between matches
    Component { id: lobbiesComp; LobbiesScreen {} }
    Component { id: lobbyComp; LobbyRoomScreen { objectName: "lobby" } }
    Component { id: boardComp; LeaderboardScreen {} }
    Component { id: playersComp; PlayersScreen {} }
    Component { id: inviteComp; InviteScreen {} }
    Component { id: tournamentsComp; TournamentsScreen {} }
    Component { id: tournamentRoomComp; TournamentRoomScreen {} }
    // the game's window, as the launcher's screens know it: it is in the game's own program (GameHost)
    QtObject {
        id: gameWin
        readonly property bool visible: gameHost.open
        readonly property string set: gameHost.set
        readonly property string mode: gameHost.mode
        readonly property bool active: gameHost.active
        function bringForward() { gameHost.bringForward() }
    }
}
