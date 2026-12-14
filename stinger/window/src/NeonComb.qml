import QtQuick

// Honeycomb that spills in from one corner and fades out: some cells lit, a few glowing. Drawn once; `lit` picks a different pattern.
Canvas {
    id: comb
    property color ink: "#a24bd6"
    property var lights: ["#3fbf7f", "#a24bd6", "#e0b040", "#e0264a"]
    property real cell: 26
    property int corner: Qt.TopRightCorner
    property int lit: 7                  // seed
    property real strength: 1
    Accessible.ignored: true
    onInkChanged: requestPaint(); onLightsChanged: requestPaint(); onCellChanged: requestPaint(); onCornerChanged: requestPaint(); onLitChanged: requestPaint(); onStrengthChanged: requestPaint()
    onWidthChanged: requestPaint(); onHeightChanged: requestPaint(); onVisibleChanged: if (visible) requestPaint()
    onPaint: {
        const c = getContext("2d"); c.reset(); let seed = lit * 7919
        function rnd() { seed = (seed * 1103515245 + 12345) % 2147483648; return seed / 2147483648 }
        const r = cell, w = Math.sqrt(3) * r, cx = corner === Qt.TopRightCorner || corner === Qt.BottomRightCorner ? width : 0, cy = corner === Qt.BottomLeftCorner || corner === Qt.BottomRightCorner ? height : 0
        if (width <= 0 || height <= 0 || cell <= 0) return
        for (let row = -1; row * 1.5 * r < height + r; ++row) for (let col = -1; col * w < width + w; ++col) {
            const x = col * w + (row % 2 ? w / 2 : 0), y = row * 1.5 * r, d = Math.sqrt(Math.pow((x - cx) / width, 2) + Math.pow((y - cy) / height, 2)), near = Math.max(0, 1 - d), p = rnd(), q = rnd()
            if (near <= 0.02) continue
            c.beginPath(); for (let i = 0; i < 6; ++i) { const a = Math.PI / 6 + i * Math.PI / 3, px = x + (r - 2) * Math.cos(a), py = y + (r - 2) * Math.sin(a); if (i) c.lineTo(px, py); else c.moveTo(px, py) } c.closePath()
            const colour = lights[Math.floor(q * lights.length)], on = p < 0.16 * near + 0.02
            c.shadowBlur = 0; c.globalAlpha = strength * near * (on ? 0.30 : 0.05); c.fillStyle = on ? colour : ink; c.fill()
            c.globalAlpha = strength * near * (on ? 1 : 0.42); c.strokeStyle = on ? colour : ink; c.lineWidth = on ? 1.8 : 1; c.shadowColor = colour; c.shadowBlur = on ? r * 0.7 : 0; c.stroke()
        }
        c.globalAlpha = 1; c.shadowBlur = 0
    }
}
