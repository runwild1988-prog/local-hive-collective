import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
StingerDialog {
    id:root
    required property var controls
    property bool available:false
    property bool llamaServerSetup:false
    title:qsTr("Model folders")
    onOpened:controls.refreshModelFolders()
    onAboutToHide:{controls.cancelModelFolderPicker();pathEntry.text="";programEntry.text=""}
    contentItem:ColumnLayout {
        ScrollView {id:bodyScroll;objectName:"modelFoldersScroll";Layout.fillWidth:true;Layout.fillHeight:true;Layout.minimumHeight:0;implicitHeight:0;clip:true;contentWidth:availableWidth
            Material.theme:root.theme.light?Material.Light:Material.Dark
            Material.background:root.theme.background;Material.foreground:root.theme.foreground;Material.accent:root.theme.accent
            ScrollBar.vertical.policy:ScrollBar.AlwaysOn
            ColumnLayout {width:Math.max(0,bodyScroll.availableWidth-bodyScroll.ScrollBar.vertical.width-8)
        PlainLabel {color:root.theme.foreground;Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Choose the folder containing your GGUF models. Linking reads the files without changing them. Choose a model from Chat model when the scan finishes.")}
        PlainLabel {color:root.theme.foreground;objectName:"llamaServerStatus";Layout.fillWidth:true;visible:root.llamaServerSetup;wrapMode:Text.WrapAnywhere;textFormat:Text.PlainText
            text:!root.controls.llamaServerKnown?qsTr("llama-server: refresh to check its location."):root.controls.llamaServerFound?qsTr("llama-server: found at %1").arg(root.controls.llamaServerPath):root.controls.llamaServerSuggestions.length>0?qsTr("Choose a program below. Stinger checks it before saving your choice."):qsTr("llama-server: not found. It runs the models in your folders (from llama.cpp).")}
        Repeater {model:root.llamaServerSetup&&!root.controls.llamaServerFound?root.controls.llamaServerSuggestions:[]
            delegate:ColumnLayout {
                required property string modelData
                required property int index
                Layout.fillWidth:true
                PlainLabel {color:root.theme.foreground;objectName:"llamaServerSuggestion"+index;Layout.fillWidth:true;wrapMode:Text.WrapAnywhere;textFormat:Text.PlainText;text:qsTr("Possible llama-server: %1").arg(modelData)}
                GlowButton {appearance:root.theme;reducedMotion:true;objectName:"useSuggestedLlamaServer"+index;text:qsTr("Use this one");enabled:root.available&&!root.controls.working;onClicked:root.controls.setLlamaServerPath(modelData)}
            }
        }
        PlainLabel {color:root.theme.foreground;objectName:"llamaServerHelp";Layout.fillWidth:true;visible:root.llamaServerSetup&&!root.controls.llamaServerFound&&root.controls.llamaServerSuggestions.length===0;wrapMode:Text.Wrap;textFormat:Text.PlainText
            text:qsTr("Choose the program file named llama-server where llama.cpp was built or unpacked, usually in llama.cpp/build/bin. Your .gguf model files go in the model folder below.")}
        Flow {Layout.fillWidth:true;spacing:8;visible:root.llamaServerSetup&&!root.controls.llamaServerFound&&root.controls.llamaServerSuggestions.length===0
            GlowButton {appearance:root.theme;reducedMotion:true;objectName:"llamaCppHelp";text:qsTr("Get llama.cpp / build instructions");onClicked:Qt.openUrlExternally("https://github.com/ggml-org/llama.cpp")}
        }
        Flow {Layout.fillWidth:true;spacing:8;visible:root.llamaServerSetup
            GlowButton {appearance:root.theme;reducedMotion:true;objectName:"chooseLlamaServer";text:qsTr("Find llama-server…");enabled:root.available&&!root.controls.working;onClicked:root.controls.chooseLlamaServer()}
            GlowButton {appearance:root.theme;reducedMotion:true;objectName:"forgetLlamaServer";text:qsTr("Forget");visible:root.llamaServerSetup&&(root.controls.llamaServerChosen||root.controls.llamaServerProblem.length>0);enabled:root.available&&!root.controls.working;onClicked:root.controls.setLlamaServerPath("")}
        }
        PlainLabel {color:root.theme.foreground;objectName:"llamaServerProblem";Layout.fillWidth:true;visible:root.llamaServerSetup&&text.length>0;wrapMode:Text.Wrap;textFormat:Text.PlainText;text:root.controls.llamaServerProblem}
        RowLayout {Layout.fillWidth:true;visible:root.llamaServerSetup
            TextField {color:root.theme.foreground;placeholderTextColor:Qt.rgba(root.theme.foreground.r,root.theme.foreground.g,root.theme.foreground.b,0.6);id:programEntry;objectName:"llamaServerPathEntry";Layout.fillWidth:true;Layout.minimumWidth:0;placeholderText:qsTr("Or enter the full path to llama-server");enabled:root.available&&!root.controls.working;onAccepted:useProgram.clicked()}
            GlowButton {id:useProgram;appearance:root.theme;reducedMotion:true;objectName:"useLlamaServerPath";text:qsTr("Use this program");enabled:root.available&&!root.controls.working&&programEntry.text.length>0;onClicked:{if(enabled)root.controls.setLlamaServerPath(programEntry.text)}}
        }
        Flow {Layout.fillWidth:true;spacing:8
            GlowButton {appearance:root.theme;reducedMotion:true;objectName:"chooseModelFolder";text:qsTr("Choose model folder");enabled:root.available&&!root.controls.working;onClicked:root.controls.chooseModelFolder()}
            GlowButton {appearance:root.theme;reducedMotion:true;text:qsTr("Refresh");enabled:root.available&&!root.controls.working;onClicked:root.controls.refreshModelFolders()}
        }
        RowLayout {Layout.fillWidth:true
            TextField {color:root.theme.foreground;placeholderTextColor:Qt.rgba(root.theme.foreground.r,root.theme.foreground.g,root.theme.foreground.b,0.6);id:pathEntry;objectName:"modelFolderPath";Layout.fillWidth:true;Layout.minimumWidth:0;placeholderText:qsTr("Or enter the full folder path");enabled:root.available&&!root.controls.working;onAccepted:link.clicked()}
            GlowButton {id:link;appearance:root.theme;reducedMotion:true;objectName:"linkModelFolder";text:qsTr("Link folder");enabled:root.available&&!root.controls.working&&pathEntry.text.length>0;onClicked:{if(enabled)root.controls.linkModelFolder(pathEntry.text)}}
        }
        PlainLabel {color:root.theme.foreground;Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.controls.status;textFormat:Text.PlainText}
        PlainLabel {color:root.theme.foreground;Layout.fillWidth:true;visible:root.controls.modelFolders.length===0&&!root.controls.working;text:qsTr("No model folders linked.")}
        ListView {id:folders;objectName:"modelFolderList";Layout.fillWidth:true;Layout.preferredHeight:Math.max(120,Math.min(contentHeight,300));clip:true;spacing:12;model:root.controls.modelFolders
            ScrollBar.vertical:ScrollBar {}
            delegate:ColumnLayout {
                required property var modelData
                required property int index
                width:folders.width;spacing:6
                PlainLabel {color:root.theme.foreground;Layout.fillWidth:true;text:modelData.path;textFormat:Text.PlainText;wrapMode:Text.WrapAnywhere;font.bold:true}
                PlainLabel {color:root.theme.foreground;Layout.fillWidth:true;visible:!modelData.here;text:qsTr("Folder is currently unavailable. Reconnect the drive and refresh.");wrapMode:Text.Wrap}
                PlainLabel {color:root.theme.foreground;Layout.fillWidth:true;text:modelData.models.length?modelData.models.map(m=>m.title).join("\n"):qsTr("No supported chat models found.");textFormat:Text.PlainText;wrapMode:Text.Wrap}
                PlainLabel {color:root.theme.foreground;Layout.fillWidth:true;visible:modelData.problems.length>0;text:modelData.problems.join("\n");textFormat:Text.PlainText;wrapMode:Text.Wrap}
                GlowButton {appearance:root.theme;reducedMotion:true;objectName:"unlinkModelFolder"+index;text:qsTr("Unlink folder");enabled:root.available&&!root.controls.working;onClicked:root.controls.unlinkModelFolder(modelData.path)}
                Rectangle {Layout.fillWidth:true;height:1;color:root.theme.foreground;opacity:.2}
            }
        }
            }
        }
        GlowButton {appearance:root.theme;reducedMotion:true;objectName:"closeModelFolders";text:qsTr("Close");onClicked:root.close()}
    }
}
