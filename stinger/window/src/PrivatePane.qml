import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtMultimedia
Rectangle {
    id: root
    required property var controller
    color: "#241332"
    readonly property var chat: controller.chat
    Material.theme: Material.Dark
    Material.accent: "#c084fc"
    function eraseDraft(){password.clear();message.clear()}
    Connections {target:controller;function onChanged(){if(!controller.unlocked)root.eraseDraft()}}
    ColumnLayout {
        anchors.fill:parent;anchors.margins:16;spacing:8
        PlainLabel {text:controller.unlocked?qsTr("PRIVATE · Vault unlocked"):qsTr("PRIVATE · Locked");font.bold:true;font.pixelSize:22;color:"#e9d5ff";Layout.fillWidth:true;wrapMode:Text.Wrap}
        PlainLabel {text:controller.status;textFormat:Text.PlainText;wrapMode:Text.Wrap;Layout.fillWidth:true;color:"#eee"}
        PlainLabel {text:qsTr("Separate locked vault. Chat is not saved. Media stays encrypted on disk and unlocks here for 14 minutes.");wrapMode:Text.Wrap;Layout.fillWidth:true;color:"#ddd"}
        RowLayout {visible:!controller.unlocked
            TextField {id:password;objectName:"privatePassword";echoMode:TextInput.Password;placeholderText:qsTr("Vault password");enabled:controller.privacyReady && !controller.working;Layout.fillWidth:true;onAccepted:{controller.unlock(text);clear()}}
            Button {objectName:"privateUnlock";text:qsTr("Unlock");enabled:controller.privacyReady && !controller.working && password.text.length>=12;onClicked:{controller.unlock(password.text);password.clear()}}
        }
        RowLayout {
            Button {objectName:"privateLock";text:qsTr("Lock and clear");enabled:controller.unlocked;onClicked:controller.lock()}
            Button {text:qsTr("Refresh private media");enabled:controller.unlocked;onClicked:controller.refreshMedia()}
            Button {text:qsTr("Stop");enabled:controller.unlocked && root.chat.busy;onClicked:root.chat.stop()}
        }
        SplitView {
            Layout.fillWidth:true;Layout.fillHeight:true;visible:controller.unlocked
            ColumnLayout {
                SplitView.fillWidth:true;SplitView.minimumWidth:250
                ListView {
                    Layout.fillWidth:true;Layout.fillHeight:true;model:root.chat.messageModel;spacing:10;clip:true
                    ScrollBar.vertical:ScrollBar{}
                    onCountChanged:positionViewAtEnd()
                    delegate:TextEdit {required property var entry;readonly property var modelData:entry;width:ListView.view.width-12;text:modelData.role+": "+modelData.body;readOnly:true;selectByMouse:true;textFormat:TextEdit.PlainText;wrapMode:TextEdit.Wrap;color:"#eee"}
                }
                PlainLabel {visible:root.chat.approval.length>0;text:root.chat.approval;textFormat:Text.PlainText;wrapMode:Text.Wrap;Layout.fillWidth:true;color:"#eee"}
                RowLayout {visible:root.chat.approval.length>0
                    Button {text:qsTr("Allow this action");onClicked:root.chat.approve(true)}
                    Button {text:qsTr("Decline");onClicked:root.chat.approve(false)}
                }
                TextArea {id:message;objectName:"privateMessage";Layout.fillWidth:true;Layout.preferredHeight:80;placeholderText:qsTr("Private message…");textFormat:TextEdit.PlainText;wrapMode:TextEdit.Wrap}
                Button {objectName:"privateSend";text:qsTr("Send privately");enabled:controller.unlocked && root.chat.connected && !root.chat.busy && !root.chat.uncertain && message.text.trim().length>0;onClicked:if(root.chat.send(message.text))message.clear()}
            }
            ColumnLayout {
                SplitView.preferredWidth:300;SplitView.minimumWidth:210
                PlainComboBox {id:mediaChoice;Layout.fillWidth:true;model:controller.media;textRole:"label";valueRole:"path";displayText:currentIndex<0?qsTr("No private media yet"):currentText;onActivated:controller.play(currentValue)}
                Button {text:qsTr("Play selected media");enabled:mediaChoice.currentIndex>=0;onClicked:controller.play(mediaChoice.currentValue)}
                Item {Layout.fillWidth:true;Layout.fillHeight:true
                    VideoOutput {id:video;anchors.fill:parent;fillMode:VideoOutput.PreserveAspectFit;visible:controller.image.length===0;Component.onCompleted:controller.setVideoSink(videoSink)}
                    Image {anchors.fill:parent;fillMode:Image.PreserveAspectFit;cache:false;source:controller.image;visible:source.toString().length>0}
                }
                Slider {Layout.fillWidth:true;from:0;to:controller.duration;value:controller.position;enabled:controller.duration>0;onMoved:controller.seek(value)}
                RowLayout {Button{text:qsTr("Pause");onClicked:controller.pause()}Button{text:qsTr("Resume");onClicked:controller.resume()}}
            }
        }
        Item {visible:!controller.unlocked;Layout.fillHeight:true}
    }
}
