import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Button {
    id: button
    property var appearance: null
    property bool neonEnabled: appearance ? appearance.neon === true : true
    property color neon: appearance ? appearance.accent : "#3fbf7f"
    property color ink: "#172307"
    property color textInk: appearance ? appearance.foreground : "#f5f0fa"
    leftPadding: 12; rightPadding: 12; topPadding: 6; bottomPadding: 6
    property bool main: false
    implicitHeight: Math.max(40, implicitContentHeight + topPadding + bottomPadding)
    Layout.minimumHeight: neonEnabled ? 40 : implicitHeight
    // Keep the native button and its accessibility/keyboard behavior. Only
    // The test client replaces its visual background.
    Component.onCompleted: {
        if (background) background.opacity = Qt.binding(function() { return button.neonEnabled ? 0 : 1 })
    }
    onNeonChanged: plate.requestPaint()
    onMainChanged: plate.requestPaint()
    onHoveredChanged: plate.requestPaint()
    onDownChanged: plate.requestPaint()
    onVisualFocusChanged: plate.requestPaint()
    Canvas {
        id: plate; anchors.fill: parent; z: -1; visible: button.neonEnabled
        opacity: button.enabled ? 1 : 0.4
        onWidthChanged: requestPaint(); onHeightChanged: requestPaint()
        onPaint: {
            const c = getContext("2d"), k = 10, m = 3; c.reset(); c.beginPath()
            c.moveTo(m+k,m); c.lineTo(width-m,m); c.lineTo(width-m,height-m-k)
            c.lineTo(width-m-k,height-m); c.lineTo(m,height-m); c.lineTo(m,m+k); c.closePath()
            const lit = button.hovered || button.visualFocus
            c.fillStyle = button.main ? button.neon : Qt.rgba(button.neon.r,button.neon.g,button.neon.b,button.down ? .3 : lit ? .18 : .06)
            c.fill(); c.strokeStyle = button.neon; c.lineWidth = lit ? 2 : 1.2; c.stroke()
        }
    }
    contentItem: PlainText {
        text: button.text; font: button.font; elide: Text.ElideRight
        color: button.neonEnabled ? (button.main ? button.ink : button.textInk) : button.appearance ? button.textInk : button.palette.buttonText
        opacity: button.enabled ? 1 : .5
        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
    }
}
