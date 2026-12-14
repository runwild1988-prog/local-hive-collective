import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
ComboBox {
    id: control
    contentItem: PlainText {
        text: control.displayText; font: control.font
        color: control.enabled ? control.Material.foreground : control.Material.hintTextColor
        verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
        leftPadding: control.mirrored ? control.indicator.width + control.spacing : 12
        rightPadding: control.mirrored ? 12 : control.indicator.width + control.spacing
    }
    delegate: ItemDelegate {
        id: choice
        required property int index
        width: control.width
        highlighted: control.highlightedIndex === index
        contentItem: PlainLabel {
            text: control.textAt(index); font: control.font
            color: choice.enabled ? control.Material.foreground : control.Material.hintTextColor
            verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
        }
    }
}
