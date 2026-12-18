import QtQuick
import QtQuick.Window

// The game's window: the whole of UltimateArcadeGame.exe's screen, a program apart from the launcher (its own taskbar
// entry, so a stream can capture it alone). It hosts GameScreen (the picture, the pause menu, the online banners) from
// the moment a game starts until it ends; then it goes and the launcher comes back. Its display follows the games'
// setting (full screen or a window, F11 or Alt+Enter switches it); as a window it keeps its own place. The launcher
// tells it what to play (GameLink: open, switchTo, bringForward, close_); it tells the launcher how it stands (report).
// The controllers are its own while it is the window the player is in, and in an online match always (the launcher
// leaves them alone then: InputHub's controllersOn on both sides).
Window {
    id: gw
    objectName: "gameWindow"
    property string set
    property string mode: "arcade"
    property bool testActive: false   // --latency-test: plays on as the active window does, focus or not
    property bool exiting: false      // the process is ending: its X closes it
    readonly property var screenItem: loader.item   // the GameScreen, while a game is on
    readonly property bool netGame: mode === "link" || mode === "net"  // (not "online": that name is the online state)
    readonly property string gameTitle: {
        const g = library.games.find(g => g.set === set)
        return g ? g.title : "Mortal Kombat"
    }

    minimumWidth: 640
    minimumHeight: 480
    color: "black"
    title: gameTitle + " - Ultimate Arcade Online"

    // the screens are drawn at this window's own scale
    Binding { target: Theme; property: "s"; value: Math.min(gw.width / 1920, gw.height / 1080) }

    // the controllers: this window's while it is the one the player is in, and all through an online match
    Binding {
        target: input
        property: "controllersOn"
        value: gw.visible && (gw.active || gw.testActive || gw.netGame)
    }
    // a local game's: only while its window is the one in front (Windows can leave two programs each with an active
    // window; only one is in front)
    Binding { target: input; property: "inFrontOnly"; value: !gw.netGame && !gw.testActive }

    // how it stands, for the launcher (its banner, its controllers, Presence)
    function report() { gameLink.windowState(visible, set, mode, active || testActive) }
    onVisibleChanged: report()
    onSetChanged: report()
    onModeChanged: report()

    readonly property bool fullScreen: appSettings.gamesFullscreen
    onFullScreenChanged: if (visible) showDisplay()
    function showDisplay() {
        const now = visibility
        if (fullScreen) {
            if (now !== Window.FullScreen) visibility = Window.FullScreen
        } else if (now !== Window.Windowed && now !== Window.Maximized) {
            visibility = Window.Windowed
        }
    }
    function toggleFullScreen() { appSettings.gamesFullscreen = !appSettings.gamesFullscreen }

    // a game was started (emu.play or playNet was called); its screen was set by GameLink (the launcher's)
    function open(forSet, forMode) {
        loader.active = false
        set = forSet
        mode = forMode
        const r = appSettings.gameWindowPlace(minimumWidth, minimumHeight, gw)
        // a plain window again before its place is set: hidden full screen last time, Qt would still have it full
        // screen, and it came back at this place without a frame, full screen to Qt, which F11 could not undo
        appSettings.plainWindowState(gw)
        x = r.x
        y = r.y
        width = r.width
        height = r.height
        loader.active = true
        settle()
        showDisplay()   // sets visibility, which shows the window (it is hidden until then)
        bringForward()
    }
    // an online match the server set up comes to the window a local game is in (Training while a search waited): the
    // game's screen changes, the window stays as it is (GameSession::playLink stopped that game for the match's)
    function switchTo(forSet, forMode) {
        loader.active = false
        set = forSet
        mode = forMode
        loader.active = true
        settle()
        bringForward()
    }
    function bringForward() {
        if (visibility === Window.Minimized) visibility = fullScreen ? Window.FullScreen : Window.Windowed
        raise()
        requestActivate()
    }
    // the game is over (or left): the window goes, and the launcher is in front again
    function close_() {
        if (!visible) return
        keepPlace()
        input.gameMode = false
        gameLink.allowLauncher()   // the launcher may take the foreground now
        visibility = Window.Hidden
        loader.active = false
    }
    // GameScreen's way out (QUIT TO MENU, LEAVE MATCH, the end screen)
    function leaveGame() {
        emu.stop()
        close_()
    }

    // an online match the server set up: its game comes up wherever the player is, and goes once it is over
    Connections {
        target: emu
        function onLinkStarted(set) {
            if (gw.visible && gw.mode !== "link") gw.switchTo(set, "link")  // it took the emulator: the window too
            else if (!gw.visible) gw.open(set, "link")
        }
        function onLinkParked() {
            if (gw.visible && gw.mode === "link") gw.close_()
        }
    }
    // the controllers and keys steer the game's own menus
    Connections {
        target: input
        function onNav(a) { if (gw.screenItem) gw.screenItem.nav(a) }
        function onPauseRequested() { if (gw.screenItem) gw.screenItem.pauseRequested() }
    }

    // the window as a plain window, kept for the next game once it stands still
    function keepPlace() { if (visibility === Window.Windowed) appSettings.keepGameWindow(Qt.rect(x, y, width, height)) }
    Timer { id: placeTimer; interval: 600; onTriggered: gw.keepPlace() }
    onXChanged: placeTimer.restart()
    onYChanged: placeTimer.restart()
    onWidthChanged: placeTimer.restart()
    onHeightChanged: placeTimer.restart()

    // the X or Alt+F4: a local game quits to the menu; an online match opens its pause menu, whose LEAVE MATCH decides
    onClosing: (close) => {
        if (!visible || exiting) return
        close.accepted = false
        if (screenItem) screenItem.closeRequested()
        else close_()
    }
    // the player went to another window: a local game pauses; an online match cannot, it runs on
    // Windows can take the focus away for a moment while the window is shown or goes between full screen and a
    // window: that is not the player leaving, so a focus lost then counts only if it is still gone once it settles
    property bool lostWhileSettling: false
    Timer {
        id: settleTimer
        interval: 1500
        onTriggered: {
            if (gw.lostWhileSettling && !gw.active && !gw.testActive && gw.visible && gw.screenItem) gw.screenItem.focusLost()
            gw.lostWhileSettling = false
        }
    }
    function settle() { lostWhileSettling = false; settleTimer.restart() }
    onVisibilityChanged: settle()
    onActiveChanged: {
        report()
        if (!active) input.clearKeys()  // keys held as the focus went: their releases will not come here
        if (active || !visible || !screenItem || testActive) return
        if (settleTimer.running) lostWhileSettling = true
        else screenItem.focusLost()
    }

    Item {
        anchors.fill: parent
        focus: true
        Keys.onPressed: (e) => {
            if (e.key === Qt.Key_F3) {  // a report of what the window shows, to the server (Report.h)
                if (!e.isAutoRepeat) gameLink.report()
                e.accepted = true; return
            }
            if (e.key === Qt.Key_F11 || ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) &&
                                         (e.modifiers & Qt.AltModifier))) {  // F11 or Alt+Enter
                gw.toggleFullScreen(); e.accepted = true; return
            }
            if (input.keyEvent(e.key, true, e.isAutoRepeat)) e.accepted = true
        }
        Keys.onReleased: (e) => {
            if (!e.isAutoRepeat && input.keyEvent(e.key, false, false)) e.accepted = true
        }

        // the pointer is out of the way while the game is played; its menu, the end screen and a rating have it back
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.NoButton
            hoverEnabled: true
            cursorShape: gw.screenItem && (gw.screenItem.menuOpen || gw.screenItem.endReason !== "" || online.canRate)
                         ? Qt.ArrowCursor : Qt.BlankCursor
        }

        Loader {
            id: loader
            anchors.fill: parent
            active: false
            sourceComponent: GameScreen {
                app: gw
                set: gw.set
                mode: gw.mode
                windowActive: gw.active || gw.testActive
                unit: 1
            }
        }
    }
}
