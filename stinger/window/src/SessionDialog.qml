import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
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
    title:qsTr("Chat options")
    readonly property bool idle:backend.featuresAvailable&&backend.connected&&!backend.busy&&!backend.uncertain&&!backend.chatControlPending&&backend.sessionAction.length===0&&!backend.controls.working&&!backend.app.working&&!backend.controls.recording
    onOpened:backend.catalog.refresh()
    contentItem:ColumnLayout {
        LayoutMirroring.enabled:root.rightToLeft;LayoutMirroring.childrenInherit:true
        ScrollView {id:scroll;Layout.fillWidth:true;Layout.fillHeight:true;contentWidth:availableWidth;clip:true
            ColumnLayout {width:scroll.availableWidth;spacing:18
                PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("These switches apply to this chat. Settings controls the defaults for new chats.")}
                RowLayout {Layout.fillWidth:true
                PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Think longer")}
                Switch {objectName:"thinkingSwitch";Accessible.name:qsTr("Think longer");checked:root.backend.thinking
                    enabled:root.idle&&root.backend.sessionKnown&&root.backend.catalog.state==="ready"&&root.backend.catalog.modelInfo.thinks===true
                    onClicked:{let requested=checked;checked=Qt.binding(()=>root.backend.thinking);root.backend.setThinking(requested)}
                }
                }
                PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.backend.catalog.state!=="ready"?qsTr("Check model support before changing thinking."):root.backend.catalog.modelInfo.thinks?qsTr("Spend longer reasoning on difficult questions."):qsTr("This model does not provide a thinking switch.")}
                RowLayout {Layout.fillWidth:true
                PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Auto-continue")}
                Switch {objectName:"autoContinueSwitch";Accessible.name:qsTr("Auto-continue");checked:root.backend.autoContinue
                    enabled:root.idle&&root.backend.sessionKnown;onClicked:{let requested=checked;checked=Qt.binding(()=>root.backend.autoContinue);root.backend.setAutoContinue(requested)}
                }
                }
                PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Keep going when an answer reaches a limit. Stop still ends a running answer.")}
                PlainLabel {objectName:"contextUsage";Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.backend.contextPercent<0?qsTr("Chat usage is not available yet."):qsTr("Chat memory: %1% toward automatic compaction").arg(root.backend.contextPercent.toLocaleString(Qt.locale(),'f',0))}
                ProgressBar {Layout.fillWidth:true;from:0;to:100;value:Math.max(0,root.backend.contextPercent);visible:root.backend.contextPercent>=0}
                PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;visible:root.backend.catalog.state==="ready";text:qsTr("Configured context: %1 tokens. The assistant summarizes earlier messages before this fills up.").arg(Number(root.backend.catalog.modelInfo.context||0).toLocaleString(Qt.locale(),'f',0))}
                ChipButton {appearance:root.theme;objectName:"compactChat";text:qsTr("Compact chat…");enabled:root.idle&&root.backend.sessionKnown&&root.backend.currentChat.length>0;onClicked:confirmation.open()}
                PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;visible:!root.backend.sessionKnown;text:qsTr("Waiting for confirmed chat options. Reconnect if this does not update.")}
                PlainLabel {objectName:"sessionStatus";Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.backend.status;textFormat:Text.PlainText}
            }
        }
        Flow {Layout.fillWidth:true;spacing:8
            ChipButton {appearance:root.theme;text:qsTr("Check model support");enabled:root.idle&&root.backend.catalog.state!=="loading";onClicked:root.backend.catalog.refresh()}
            ChipButton {appearance:root.theme;objectName:"closeSession";text:qsTr("Close");onClicked:root.close()}
        }
    }
    StingerDialog {
        id:confirmation;objectName:"compactConfirmation";theme:root.theme;rightToLeft:root.rightToLeft;title:qsTr("Compact this chat?");height:Math.min(parent.height-24,440)
        contentItem:ColumnLayout {
            LayoutMirroring.enabled:root.rightToLeft;LayoutMirroring.childrenInherit:true
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("The assistant will replace the earlier part of this chat on screen with a summary, including picture and video cards. Their files stay. The latest exchange stays. Details can be lost. If the summary fails, the chat stays as it was. Stop only works while waiting for the graphics card.")}
            RowLayout {
                ChipButton {appearance:root.theme;objectName:"confirmCompact";text:qsTr("Compact");enabled:root.idle;onClicked:{confirmation.close();root.backend.compactChat()}}
                ChipButton {appearance:root.theme;text:qsTr("Cancel");onClicked:confirmation.close()}
            }
        }
    }
    onClosed:confirmation.close()
}
