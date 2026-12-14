import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
Dialog {
    implicitWidth:760;implicitHeight:760
    id:root
    required property var theme
    property bool rightToLeft:false
    anchors.centerIn:Overlay.overlay
    width:Math.min(parent.width-24,760);height:Math.min(parent.height-24,760)
    Overlay.modal:Rectangle {color:root.theme.neon===true?"#c00a0814":root.Material.backgroundDimColor}
    modal:true;focus:true;closePolicy:Popup.NoAutoClose
    Material.theme:theme.light?Material.Light:Material.Dark
    Material.background:theme.background;Material.foreground:theme.foreground;Material.accent:theme.accent
    background:Rectangle {color:root.theme.background;radius:root.theme.radius;border.color:root.theme.neon===true?root.theme.accent:root.theme.foreground}
    header:PlainLabel {text:root.title;textFormat:Text.PlainText;wrapMode:Text.Wrap;color:root.theme.foreground;font.pixelSize:24;leftPadding:24;rightPadding:24;topPadding:20;bottomPadding:12}
}
