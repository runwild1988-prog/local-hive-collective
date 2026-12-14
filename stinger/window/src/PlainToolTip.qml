import QtQuick
import QtQuick.Controls
ToolTip {
    id: tip
    contentItem: PlainLabel {
        text: tip.text; font: tip.font; color: tip.palette.toolTipText
        wrapMode: Text.Wrap
    }
}
