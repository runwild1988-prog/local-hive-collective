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
    readonly property var app:backend.app
    readonly property bool ready:app.available&&!app.working&&!backend.busy&&!backend.uncertain&&backend.connected&&!backend.chatControlPending&&backend.sessionAction.length===0&&!backend.controls.working&&!backend.controls.recording
    title:qsTr("Browse files")
    onOpened:app.loadFolder("")
    onClosed:app.clearWorkspace()
    Connections {target:root.app;function onReset(){root.close()}}
    contentItem:ColumnLayout {
        LayoutMirroring.enabled:root.rightToLeft;LayoutMirroring.childrenInherit:true
        PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Look through the places your assistant may read. Files are not changed here.")}
        PlainLabel {objectName:"folderPath";Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.app.folder.path||qsTr("Places your assistant can read");textFormat:Text.PlainText}
        RowLayout {
            ChipButton {appearance:root.theme;objectName:"folderHome";text:qsTr("Places");enabled:root.ready;onClicked:root.app.loadFolder("")}
            ChipButton {appearance:root.theme;objectName:"folderUp";text:qsTr("Up one folder");enabled:root.ready&&Boolean(root.app.folder.path);onClicked:root.app.loadFolder(root.app.folder.parent||"")}
            ChipButton {appearance:root.theme;objectName:"folderRefresh";text:qsTr("Refresh");enabled:root.ready;onClicked:root.app.loadFolder(root.app.folder.path||"")}
        }
        SplitView {Layout.fillWidth:true;Layout.fillHeight:true;orientation:root.width>680?Qt.Horizontal:Qt.Vertical
            ScrollView {SplitView.preferredWidth:260;SplitView.minimumWidth:160;SplitView.preferredHeight:150;SplitView.minimumHeight:100;clip:true
                ListView {id:listing;objectName:"workspaceFiles";implicitHeight:150;clip:true
                    model:(root.app.folder.folders||[]).map(f=>Object.assign({},f,{folder:true})).concat(root.app.folder.files||[])
                    delegate:ItemDelegate {required property var modelData;width:listing.width;enabled:root.ready
                        text:(modelData.folder?qsTr("Folder: %1"):"%1").arg(modelData.name);height:Math.max(44,contentItem.implicitHeight+16)
                        contentItem:PlainLabel {text:parent.text;textFormat:Text.PlainText;wrapMode:Text.Wrap;verticalAlignment:Text.AlignVCenter}
                        onClicked:{if(modelData.folder)root.app.loadFolder(modelData.path);else root.app.previewFile(modelData.path)}
                    }
                    PlainLabel {anchors.centerIn:parent;visible:listing.count===0&&!root.app.working;text:qsTr("No files to show")}
                }
            }
            ColumnLayout {SplitView.fillWidth:true;SplitView.fillHeight:true;SplitView.minimumHeight:130
                PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.app.preview.name||qsTr("Select a file to preview");font.bold:true;textFormat:Text.PlainText}
                Image {objectName:"workspacePicture";Layout.fillWidth:true;Layout.fillHeight:true;visible:root.app.preview.kind==="picture";source:root.app.previewImage;fillMode:Image.PreserveAspectFit;cache:false}
                ScrollView {Layout.fillWidth:true;Layout.fillHeight:true;visible:root.app.preview.kind!=="picture";clip:true
                    TextArea {objectName:"workspaceText";text:root.app.preview.text||"";readOnly:true;selectByMouse:true;textFormat:TextEdit.PlainText;wrapMode:TextEdit.Wrap}
                }
                PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;visible:Boolean(root.app.preview.cut);text:qsTr("Preview shortened. Attach the file to use its contents in chat.")}
                PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;visible:root.app.preview.kind==="other";text:qsTr("This file has no text or picture preview.")}
            }
        }
        PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;visible:Boolean(root.app.folder.more);text:qsTr("This folder is large; only part of it is listed.")}
        PlainLabel {objectName:"workspaceStatus";Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.app.status||root.backend.controls.status;textFormat:Text.PlainText}
        Flow {Layout.fillWidth:true;spacing:8
            ChipButton {appearance:root.theme;objectName:"attachPreview";text:qsTr("Attach to chat");enabled:root.ready&&Boolean(root.app.preview.path);onClicked:root.backend.attachPreviewFile()}
            ChipButton {appearance:root.theme;objectName:"closeWorkspace";text:qsTr("Close");enabled:!root.app.working;onClicked:root.close()}
        }
    }
}
