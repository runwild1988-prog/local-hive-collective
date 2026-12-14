import QtQuick

// Decorative only: redraw on geometry/palette changes, never on a timer.
Canvas {
    id: comb
    property color ink: "#c79aff"
    property color highlight: "#b9ed68"
    property real cellSize: 23
    Accessible.ignored: true
    onInkChanged: requestPaint()
    onHighlightChanged: requestPaint()
    onCellSizeChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    onVisibleChanged: if (visible) requestPaint()
    onPaint: {
        const ctx = getContext("2d")
        ctx.clearRect(0, 0, width, height)
        const r = Math.max(8, cellSize), h = Math.sqrt(3) * r
        ctx.lineWidth = 1
        for (let col = 0; col < width / (1.5 * r) + 1; ++col) {
            for (let row = 0; row < height / h + 1; ++row) {
                const x = col * 1.5 * r, y = row * h + (col % 2) * h / 2
                ctx.beginPath()
                for (let side = 0; side < 6; ++side) {
                    const a = side * Math.PI / 3
                    if (side === 0) ctx.moveTo(x + r * Math.cos(a), y + r * Math.sin(a))
                    else ctx.lineTo(x + r * Math.cos(a), y + r * Math.sin(a))
                }
                ctx.closePath()
                ctx.strokeStyle = (col + row) % 7 === 0 ? highlight : ink
                ctx.stroke()
            }
        }
    }
}
