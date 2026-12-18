import QtQuick
import QtQuick.Window

// The game's own top-level window, apart from the launcher's: its own taskbar entry, so Alt+Tab goes between the two.
// It hosts GameScreen (the picture, the pause menu, the online banners) from the moment a game starts until it ends.
// Its display follows the games' setting (full screen or a window, F11 or Alt+Enter switches it); as a window it keeps its own
// place, apart from the launcher's. Main.qml opens and closes it (open, leave).
Window {
    id: gw
    objectName: "gameWindow"
    property var app           // the launcher's window
    property string set
    property string mode: "arcade"
    property bool testActive: false   // --latency-test: plays on as the active window does, focus or not
    readonly property var screenItem: loader.item   // the GameScreen, while a game is on
    readonly property string gameTitle: {
        const g = library.games.find(g => g.set === set)
        return g ? g.title : "Mortal Kombat"
    }

    transientParent: null      // its own taskbar entry
    minimumWidth: 640
    minimumHeight: 480
    color: "black"
    title: gameTitle + " - Ultimate Arcade Online"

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

    // opens for a game that has been started (emu.play was called); on the launcher's screen
    function open(forSet, forMode) {
        loader.active = false
        set = forSet
        mode = forMode
        const r = appSettings.gameWindowPlace(minimumWidth, minimumHeight, app)
        // a plain window again before its place is set: hidden full screen last time, Qt would still have it full
        // screen, and it came back at this place without a frame, full screen to Qt, which F11 could not undo
        appSettings.plainWindowState(gw)
        screen = app.screen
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
        visibility = Window.Hidden
        loader.active = false
    }
    function nav(a) { if (screenItem) screenItem.nav(a) }
    function pauseRequested() { if (screenItem) screenItem.pauseRequested() }

    // the window as a plain window, kept for the next game once it stands still
    function keepPlace() { if (visibility === Window.Windowed) appSettings.keepGameWindow(Qt.rect(x, y, width, height)) }
    Timer { id: placeTimer; interval: 600; onTriggered: gw.keepPlace() }
    onXChanged: placeTimer.restart()
    onYChanged: placeTimer.restart()
    onWidthChanged: placeTimer.restart()
    onHeightChanged: placeTimer.restart()

    // the X or Alt+F4: a local game quits to the menu; an online match opens its pause menu, whose LEAVE MATCH decides
    onClosing: (close) => {
        if (!visible || app.exiting) return   // the app is quitting (or this window is already away)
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
        if (active || !visible || !screenItem || testActive) return
        if (settleTimer.running) lostWhileSettling = true
        else screenItem.focusLost()
    }

    Item {
        anchors.fill: parent
        focus: true
        Keys.onPressed: (e) => {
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

        // GameScreen is drawn with the launcher's scale (Theme.s); this one's own window may be another size, so it
        // is laid out at the launcher's scale and scaled to this window's
        Item {
            id: scaler
            readonly property real own: Math.min(gw.width / 1920, gw.height / 1080)
            readonly property real f: Theme.s > 0 && own > 0 ? own / Theme.s : 1
            width: gw.width / f
            height: gw.height / f
            scale: f
            transformOrigin: Item.TopLeft
            Loader {
                id: loader
                anchors.fill: parent
                active: false
                sourceComponent: GameScreen {
                    app: gw.app
                    set: gw.set
                    mode: gw.mode
                    windowActive: gw.active || gw.testActive
                    unit: scaler.f
                }
            }
        }
    }
}
