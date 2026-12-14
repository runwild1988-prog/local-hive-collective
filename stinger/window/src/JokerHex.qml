import QtQuick

// Stinger emblem: a neon honeycomb cell with a joker's grin and antennae. Drawn once, redrawn only when its size or colours change.
Canvas {
    id: hex
    property color comb: "#3fbf7f"      // outline, left
    property color comb2: "#a24bd6"     // outline, right
    property color grin: "#ff2d55"
    property color eyes: "#ffd166"
    property color fill: "#1a1228"
    property real glow: 1               // 0 to 1
    Accessible.ignored: true
    implicitWidth: 160; implicitHeight: 160
    onCombChanged: requestPaint(); onComb2Changed: requestPaint(); onGrinChanged: requestPaint(); onEyesChanged: requestPaint(); onFillChanged: requestPaint(); onGlowChanged: requestPaint()
    onWidthChanged: requestPaint(); onHeightChanged: requestPaint(); onVisibleChanged: if (visible) requestPaint()
    onPaint: {
        const c = getContext("2d"), s = Math.min(width, height), u = s / 240; c.reset(); c.translate(width / 2, height / 2 + 14 * u)
        function cell(r) { c.beginPath(); for (let i = 0; i < 6; ++i) { const a = Math.PI / 6 + i * Math.PI / 3, x = r * Math.cos(a), y = r * Math.sin(a); if (i) c.lineTo(x, y); else c.moveTo(x, y) } c.closePath() }
        function neon(colour, blur, width) { c.strokeStyle = colour; c.lineWidth = width * u; c.shadowColor = colour; c.shadowBlur = blur * u * hex.glow; c.stroke() }
        c.lineJoin = "round"; c.lineCap = "round"
        // feelers, tipped with a club and a diamond's worth of light
        for (const d of [-1, 1]) { c.beginPath(); c.moveTo(d * 22 * u, -66 * u); c.quadraticCurveTo(d * 26 * u, -96 * u, d * 52 * u, -94 * u); neon(d < 0 ? hex.comb : hex.comb2, 14, 4)
            c.beginPath(); c.arc(d * 55 * u, -94 * u, 5 * u, 0, Math.PI * 2); c.fillStyle = hex.eyes; c.shadowColor = hex.eyes; c.shadowBlur = 16 * u * hex.glow; c.fill() }
        // the cell
        cell(80 * u); c.shadowBlur = 0; c.fillStyle = hex.fill; c.fill()
        const g = c.createLinearGradient(-80 * u, -40 * u, 80 * u, 40 * u); g.addColorStop(0, hex.comb); g.addColorStop(1, hex.comb2)
        cell(80 * u); c.strokeStyle = g; c.lineWidth = 6 * u; c.shadowColor = hex.comb2; c.shadowBlur = 24 * u * hex.glow; c.stroke()
        cell(80 * u); c.strokeStyle = g; c.shadowColor = hex.comb; c.shadowBlur = 10 * u * hex.glow; c.stroke()
        c.globalAlpha = 0.35; cell(66 * u); c.shadowBlur = 0; c.strokeStyle = g; c.lineWidth = 1.5 * u; c.stroke(); c.globalAlpha = 1
        // eyes: a card diamond each, the left one scarred
        for (const d of [-1, 1]) { c.beginPath(); c.moveTo(d * 28 * u, -36 * u); c.lineTo(d * 28 * u + 13 * u, -16 * u); c.lineTo(d * 28 * u, 4 * u); c.lineTo(d * 28 * u - 13 * u, -16 * u); c.closePath()
            c.fillStyle = hex.eyes; c.shadowColor = hex.eyes; c.shadowBlur = 18 * u * hex.glow; c.fill() }
        c.shadowBlur = 0; c.strokeStyle = hex.fill; c.lineWidth = 3.5 * u; c.beginPath(); c.moveTo(-40 * u, -4 * u); c.lineTo(-17 * u, -30 * u); c.stroke()
        // the grin: wider than the face allows
        c.beginPath(); c.moveTo(-54 * u, 14 * u); c.quadraticCurveTo(0, 64 * u, 54 * u, 14 * u); c.quadraticCurveTo(0, 36 * u, -54 * u, 14 * u); c.closePath()
        c.fillStyle = "#2a0712"; c.fill(); neon(hex.grin, 20, 4)
        c.shadowBlur = 0; c.strokeStyle = hex.grin; c.lineWidth = 2 * u          // stitches for teeth
        for (let i = -4; i <= 4; ++i) { const t = (i * 10 + 54) / 108, x = i * 10, top = 14 * (1 - t) * (1 - t) + 2 * t * (1 - t) * 36 + 14 * t * t, bottom = 14 * (1 - t) * (1 - t) + 2 * t * (1 - t) * 64 + 14 * t * t
            c.beginPath(); c.moveTo(x * u, top * u); c.lineTo(x * u, bottom * u); c.stroke() }
        for (const d of [-1, 1]) { c.beginPath(); c.moveTo(d * 54 * u, 14 * u); c.quadraticCurveTo(d * 63 * u, 6 * u, d * 60 * u, -4 * u); neon(hex.grin, 14, 4) }
    }
}
