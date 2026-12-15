import QtQuick

// A bracket drawn in columns, a column a round, the matches of a round one under another with the lines to where their
// winners go. `rounds` is TournamentHub's (the ones of one bracket: winners', losers' or the final).
Item {
    id: root
    property var rounds: []
    readonly property var shown: rounds.filter(r => r.matches.some(m => !m.hidden))
    readonly property real gapW: Theme.px(34)
    readonly property real headH: Theme.px(34)
    readonly property real colW: shown.length ? Math.min(Theme.px(300), (width - (shown.length - 1) * gapW) / shown.length) : 0
    readonly property real areaH: height - headH

    Row {
        x: Math.max(0, (root.width - (root.shown.length * root.colW + (root.shown.length - 1) * root.gapW)) / 2)
        spacing: root.gapW
        Repeater {
            model: root.shown
            Item {
                id: col
                required property var modelData
                required property int index
                readonly property var matches: modelData.matches
                readonly property int n: matches.length
                readonly property int prevN: index > 0 ? root.shown[index - 1].matches.length : 0
                readonly property real slot: root.areaH / Math.max(1, n)
                readonly property real cardH: Math.min(Theme.px(104), slot - Theme.px(8))
                width: root.colW
                height: root.height

                Text {
                    width: parent.width
                    height: root.headH
                    text: col.modelData.name.toUpperCase()
                    color: Theme.dim
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    font.family: Theme.font
                    font.pixelSize: Theme.px(18)
                    font.weight: Font.Bold
                    font.letterSpacing: Theme.px(2)
                }
                Repeater {
                    model: col.matches
                    Item {
                        id: cell
                        required property var modelData
                        required property int index
                        readonly property real cy: root.headH + index * col.slot + col.slot / 2
                        x: 0
                        width: col.width
                        y: 0
                        height: parent.height
                        BracketMatch {
                            visible: !cell.modelData.hidden
                            m: cell.modelData
                            x: 0
                            y: cell.cy - col.cardH / 2
                            width: col.width
                            height: col.cardH
                        }
                        // the lines in from the matches whose winners meet here: two feeders join (the previous round
                        // has twice as many), one is a straight line (as many)
                        Repeater {
                            model: cell.modelData.hidden ? [] : col.prevN === 2 * col.n ? [0, 1] : col.prevN === col.n ? [0] : []
                            Item {
                                required property int modelData
                                readonly property bool join: col.prevN === 2 * col.n
                                readonly property real pslot: root.areaH / Math.max(1, col.prevN)
                                readonly property int feeder: join ? cell.index * 2 + modelData : cell.index
                                readonly property real fy: root.headH + feeder * pslot + pslot / 2
                                readonly property bool feederHidden: root.shown[col.index - 1].matches[feeder].hidden
                                visible: !feederHidden
                                // from the feeder's right edge to the middle of the gap
                                Rectangle {
                                    x: -root.gapW
                                    y: parent.fy - height / 2
                                    width: root.gapW / 2
                                    height: Theme.px(2)
                                    color: Theme.line
                                }
                                // up or down the middle to this match's height
                                Rectangle {
                                    visible: parent.join
                                    x: -root.gapW / 2 - width / 2
                                    y: Math.min(parent.fy, cell.cy)
                                    width: Theme.px(2)
                                    height: Math.abs(parent.fy - cell.cy)
                                    color: Theme.line
                                }
                                // into this match
                                Rectangle {
                                    x: -root.gapW / 2
                                    y: cell.cy - height / 2
                                    width: root.gapW / 2
                                    height: Theme.px(2)
                                    color: Theme.line
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
