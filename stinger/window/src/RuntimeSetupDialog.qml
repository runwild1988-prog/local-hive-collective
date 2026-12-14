import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
StingerDialog {
    id:root
    required property var setup
    required property var controls
    property bool available:false
    property string section:"connection"
    property bool loaded:false
    property bool instructionDirty:false
    property bool discardPrompt:false
    title:section==="instructions"?qsTr("Your instructions"):section==="tools"?qsTr("Shared folders and tools"):qsTr("Connect a model server")
    objectName:"runtimeSetupDialog"
    function showSection(value){section=value;loaded=false;discardPrompt=false;open();setup.refresh(value)}
    function clearDrafts(){instructions.text=setup.instructions;instructionDirty=false;discardPrompt=false}
    Connections {target:root.setup
        function onLoaded(section){
            if(section!==root.section || !root.visible)return
            if(section==="connection"){kind.currentIndex=root.setup.connection.kind==="ollama"?0:1;address.text=root.setup.connection.url||""}
            if(section==="instructions"){instructions.text=root.setup.instructions;root.instructionDirty=false}
            root.loaded=true
        }
    }
    contentItem:ColumnLayout {
        spacing:10
        ScrollView {Layout.fillWidth:true;Layout.fillHeight:true;clip:true;contentWidth:availableWidth
            ColumnLayout {width:parent.width;spacing:10
                ColumnLayout {Layout.fillWidth:true;visible:root.section==="connection"
                    PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Connect to a model server you run, then choose a model. Connecting does not send a chat message.")}
                    PlainComboBox {id:kind;objectName:"serverKind";Layout.fillWidth:true;model:["Ollama","OpenAI-compatible"];enabled:root.loaded&&!root.setup.working}
                    TextField {id:address;objectName:"serverAddress";Layout.fillWidth:true;placeholderText:"http://127.0.0.1:11434";enabled:root.loaded&&!root.setup.working;selectByMouse:true}
                    PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;visible:address.text.length>0&&!/^https?:\/\/(127\.0\.0\.1|localhost|\[::1\])(:[0-9]+)?(\/|$)/i.test(address.text);text:qsTr("This address is outside this computer. Your messages, instructions, and any tool results will be sent there when you chat.")}
                    ChipButton {appearance:root.theme;objectName:"connectServer";text:qsTr("Connect");enabled:root.available&&root.loaded&&!root.setup.working&&address.text.length>0;onClicked:root.setup.connectServer(kind.currentIndex===0?"ollama":"openai",address.text.trim())}
                    ChipButton {appearance:root.theme;objectName:"scanServers";text:qsTr("Find servers on this computer");enabled:root.available&&!root.setup.working;onClicked:root.setup.refresh("servers")}
                    Repeater {model:root.setup.servers
                        ItemDelegate {id:serverEntry;required property var modelData;Layout.fillWidth:true;text:modelData.kind+" · "+modelData.url;contentItem:PlainLabel {text:serverEntry.text;wrapMode:Text.Wrap}enabled:!root.setup.working;onClicked:{kind.currentIndex=modelData.kind==="ollama"?0:1;address.text=modelData.url}}
                    }
                    PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("After connecting, close this panel and choose a model from Models. You can also link a model folder there.")}
                }
                ColumnLayout {Layout.fillWidth:true;visible:root.section==="instructions"
                    PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Only what you write here is added as instructions. Leave this empty for no instructions. Changes apply to future messages.")}
                    TextArea {id:instructions;objectName:"ownInstructions";Layout.fillWidth:true;Layout.preferredHeight:230;wrapMode:TextEdit.Wrap;selectByMouse:true;enabled:root.loaded&&!root.setup.working;onTextChanged:root.instructionDirty=text!==root.setup.instructions}
                    ChipButton {appearance:root.theme;objectName:"saveInstructions";text:qsTr("Save instructions");enabled:root.available&&root.loaded&&!root.setup.working&&instructions.text.length<=50000;onClicked:root.setup.saveInstructions(instructions.text)}
                }
                ColumnLayout {Layout.fillWidth:true;visible:root.section==="tools"
                    PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Tools start off. Share only folders the assistant may read. Writing or editing a file asks you first. Your model must support tools.")}
                    Switch {objectName:"enableTools";text:qsTr("Allow tools in shared folders");checked:root.setup.toolsOn;enabled:root.available&&root.loaded&&!root.setup.working;onClicked:root.setup.setTools(checked)}
                    Repeater {model:root.setup.folders
                        RowLayout {required property string modelData;Layout.fillWidth:true
                            PlainLabel {Layout.fillWidth:true;text:parent.modelData;wrapMode:Text.Wrap;textFormat:Text.PlainText}
                            ChipButton {appearance:root.theme;text:qsTr("Remove");enabled:root.available&&!root.setup.working;onClicked:root.setup.removeFolder(parent.modelData)}
                        }
                    }
                    ChipButton {appearance:root.theme;objectName:"shareToolFolder";text:qsTr("Share a folder…");enabled:root.available&&root.loaded&&!root.setup.working;onClicked:root.setup.chooseFolder()}
                }
            }
        }
        PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.setup.status;textFormat:Text.PlainText}
        PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;visible:root.discardPrompt;text:qsTr("You have unsaved instructions. Save them or discard the changes before closing.")}
        RowLayout {
            ChipButton {appearance:root.theme;text:qsTr("Refresh");enabled:root.available&&!root.setup.working&&!root.instructionDirty;onClicked:root.setup.refresh(root.section)}
            ChipButton {appearance:root.theme;text:qsTr("Close");enabled:!root.setup.working;onClicked:{if(root.instructionDirty)root.discardPrompt=true;else root.close()}}
            ChipButton {appearance:root.theme;visible:root.discardPrompt;text:qsTr("Discard changes");onClicked:{root.clearDrafts();root.close()}}
        }
    }
}
