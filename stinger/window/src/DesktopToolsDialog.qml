import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
StingerDialog {
    id:root
    palette.window:theme.background
    palette.windowText:theme.foreground
    palette.text:theme.foreground
    palette.base:theme.background
    palette.button:theme.background
    palette.buttonText:theme.foreground
    palette.highlight:theme.accent
    palette.highlightedText:theme.accentForeground
    required property var backend
    readonly property bool ready:backend.app.available&&!backend.app.working&&backend.connected&&!backend.busy&&!backend.uncertain&&!backend.chatControlPending&&backend.sessionAction.length===0&&!backend.controls.working&&!backend.controls.recording
    title:qsTr("PC tools")
    onAboutToShow:backend.app.clearStatus()
    Connections {target:root.backend.app;function onReset(){root.close()}}
    contentItem:ColumnLayout {
        LayoutMirroring.enabled:root.rightToLeft;LayoutMirroring.childrenInherit:true
        PlainLabel {objectName:"cardHelp";Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Free the model’s graphics-card memory when you need it for another app. The model loads again with your next message.")}
        ChipButton {appearance:root.theme;objectName:"freeGraphicsCard";text:qsTr("Free graphics card");enabled:root.ready;onClicked:root.backend.freeGraphicsCard()}
        PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Open your assistant’s browser on this PC to sign in to a site. Close that browser when you are done so your assistant can browse again.")}
        ChipButton {appearance:root.theme;objectName:"openAssistantBrowser";text:qsTr("Open your assistant’s browser");enabled:root.ready;onClicked:root.backend.openAssistantBrowser()}
        Item {Layout.fillHeight:true}
        PlainLabel {objectName:"desktopToolsStatus";Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.backend.app.status;textFormat:Text.PlainText}
        ChipButton {appearance:root.theme;objectName:"closeDesktopTools";text:qsTr("Close");enabled:!root.backend.app.working;onClicked:root.close()}
    }
}
