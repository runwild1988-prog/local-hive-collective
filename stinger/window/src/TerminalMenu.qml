import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
StingerDialog {
    id:root
    title:qsTr("STINGER / COMMAND CENTER")
    property var actions:[]
    width:Math.min(parent.width-24,680);height:Math.min(parent.height-24,660)
    closePolicy:Popup.CloseOnEscape|Popup.CloseOnPressOutside
    background:Rectangle {
        color:"#0b1513";radius:12;border.color:"#65cda0";border.width:1
        Repeater {model:Math.max(0,Math.floor(parent.height/8));Rectangle {required property int index;y:index*8;width:parent.width;height:1;color:"#65cda0";opacity:.035}}
    }
    header:Column {padding:22;spacing:5
        PlainLabel {text:root.title;color:"#8ee8bc";font.family:"monospace";font.bold:true;font.pixelSize:18}
        PlainLabel {text:qsTr("Choose a command. You stay in control.");color:"#a6b9ae";font.pixelSize:12}
    }
    contentItem:ColumnLayout {
        TextField {id:search;objectName:"commandSearch";Layout.fillWidth:true;placeholderText:qsTr("Filter commands…");color:"#def5e8";font.family:"monospace";onAccepted:{for(let a of root.actions)if(a.enabled&&a.text.toLowerCase().indexOf(text.toLowerCase())>=0){a.trigger();break}}}
        ScrollView {id:scroll;Layout.fillWidth:true;Layout.fillHeight:true;clip:true;contentWidth:availableWidth
            ColumnLayout {width:scroll.availableWidth;spacing:3
                Repeater {model:root.actions;delegate:ItemDelegate {
                    required property var modelData
                    Layout.fillWidth:true;visible:modelData.text.toLowerCase().indexOf(search.text.toLowerCase())>=0;enabled:modelData.enabled
                    onClicked:modelData.trigger()
                    Accessible.name:modelData.text
                    contentItem:PlainLabel {text:(modelData.checkable?(modelData.checked?"[+] ":"[ ] "):"> ")+modelData.text;color:"#a9edc8";font.family:"monospace";opacity:parent.enabled?1:.35;wrapMode:Text.Wrap}
                    background:Rectangle {color:parent.hovered||parent.activeFocus?"#1c342b":"transparent";radius:4}
                }}
            }
        }
        Button {objectName:"closeCommandCenter";text:qsTr("Close");onClicked:root.close()}
    }
    onOpened:{search.text="";search.forceActiveFocus()}
}
