import QtQuick

// What a series' state says, in words, for the screens that show it (AfterMatch.qml, SearchOverlay.qml): the set's
// outcome and the Elo and rank it moved. The server's word is shown: a rank is never worked out from an Elo (wins count
// too), the direction of a change is the Elo's (a set win only ever raises a title and a loss lowers it).
//
//     SeriesText { id: words; series: online.series; account: online.account }
QtObject {
    property var series: ({})
    property string account: ""
    readonly property bool over: series.state === "over"
    readonly property string outcomeText: {
        const o = series.outcome
        if (o === "won") return series.winner === account ? "YOU WON THE SET" : "YOU LOST THE SET"
        if (o === "forfeit") return series.left === account ? "YOU LEFT THE SET: A LOSS" : "THEY LEFT: THE SET IS YOURS"
        if (o === "void") return "THE SET DID NOT COUNT"
        if (o === "timeout") return "NO REMATCH IN TIME"
        return "THE SERIES IS OVER"
    }
    // this player's Elo and rank before and after the set (series.elo[name], once a ranked set is over)
    readonly property var myElo: over ? ((series.elo || ({}))[account] || null) : null
    readonly property bool rankChanged: !!myElo && !!myElo.title_before && !!myElo.title_after &&
                                        myElo.title_before !== myElo.title_after
    readonly property bool rankUp: rankChanged && myElo.delta >= 0
    readonly property string eloText: {
        const e = (series.elo || {})[account]
        if (!e) return ""
        const d = e.delta > 0 ? "+" + e.delta : String(e.delta)
        return "ELO " + e.before + " → " + e.after + "  (" + d + ")"
    }
}
