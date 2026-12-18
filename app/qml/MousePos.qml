pragma Singleton
import QtQuick

// Where the mouse pointer was last seen moving, in the window's own pixels. A menu item makes itself the selection when the
// pointer moves over it; when a list scrolls or a carousel turns under a pointer that stands still, the items that arrive
// under it see no movement, and the selection stays with the keys or the controller.
QtObject {
    property real x: -1
    property real y: -1
}
