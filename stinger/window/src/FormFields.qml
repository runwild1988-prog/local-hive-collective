import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
ColumnLayout {
    id:root
    spacing:18
    property var fields:[]
    property var values:({})
    property var pictures:[]
    property var videos:[]
    signal edited(string key,var value)
    Repeater {
        model:root.fields
        delegate:ColumnLayout {
            id:row;spacing:6;required property var modelData
            readonly property var field:modelData
            readonly property string key:field.key
            readonly property var value:root.values[key]
            Layout.fillWidth:true
            visible:{let only=field.only||{};for(let key in only)if(only[key].indexOf(root.values[key])<0)return false;return true}
            RowLayout {Layout.fillWidth:true;visible:row.field.type==="switch"
                PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:row.field.label;textFormat:Text.PlainText;font.bold:true}
                Switch {objectName:row.field.type==="switch"?"field_"+row.key:"";checked:row.value===true;onToggled:root.edited(row.key,checked);Accessible.name:row.field.label}
            }
            PlainLabel {visible:row.field.type!=="switch";Layout.fillWidth:true;wrapMode:Text.Wrap;text:row.field.label;textFormat:Text.PlainText;font.bold:true}
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;visible:text.length>0;text:row.field.help||"";textFormat:Text.PlainText}
            Loader {
                Layout.fillWidth:true
                visible:row.field.type!=="switch"
                sourceComponent:row.field.type==="switch"?null:row.field.type==="choice"?choiceField:row.field.type==="image"?imageField:row.field.type==="clip"?clipField:row.field.type==="clips"?clipsField:(row.field.type==="long"||row.field.type==="list")?longField:shortField
            }
            Component {id:choiceField;PlainComboBox {objectName:"field_"+row.key;model:row.field.choices||[];textRole:"label";valueRole:"value";currentIndex:(row.field.choices||[]).findIndex(c=>c.value===row.value);onActivated:root.edited(row.key,currentValue);Accessible.name:row.field.label}}
            Component {id:shortField;TextField {objectName:"field_"+row.key;text:row.value===undefined?"":String(row.value);maximumLength:row.field.type==="number"?30:(row.field.max||4000);inputMethodHints:row.field.type==="number"?Qt.ImhFormattedNumbersOnly:Qt.ImhNone;onTextEdited:root.edited(row.key,text);Accessible.name:row.field.label}}
            Component {id:longField;ScrollView {implicitHeight:row.field.type==="list"?100:140
                TextArea {objectName:"field_"+row.key;text:row.field.type==="list"&&typeof row.value!=="string"?Array.from(row.value||[]).join("\n"):(row.value||"");wrapMode:TextEdit.Wrap;textFormat:TextEdit.PlainText;onTextChanged:if(activeFocus)root.edited(row.key,text);Accessible.name:row.field.label}
            }}
            Component {id:imageField;PlainComboBox {objectName:"field_"+row.key;model:root.pictures;textRole:"title";valueRole:"id";currentIndex:indexOfValue(row.value);displayText:currentIndex<0?qsTr("Choose a picture from this chat or attach one"):currentText;onActivated:root.edited(row.key,currentValue);Accessible.name:row.field.label}}
            Component {id:clipField;PlainComboBox {objectName:"field_"+row.key;model:root.videos;textRole:"title";valueRole:"id";currentIndex:indexOfValue(row.value);displayText:currentIndex<0?qsTr("Choose a video from this chat"):currentText;onActivated:root.edited(row.key,currentValue);Accessible.name:row.field.label}}
            Component {id:clipsField;ColumnLayout {
                RowLayout {Layout.fillWidth:true
                    PlainComboBox {id:clipChoice;objectName:"clipChoice";Layout.fillWidth:true;model:root.videos;textRole:"title";valueRole:"id";Accessible.name:qsTr("Video to add")}
                    Button {objectName:"addClip";text:qsTr("Add");enabled:clipChoice.currentIndex>=0;onClicked:{let a=(row.value||[]).slice();a.push(clipChoice.currentValue);root.edited(row.key,a)}}
                }
                Repeater {model:row.value||[];delegate:RowLayout {
                    id:clipRow;required property int index;required property string modelData;Layout.fillWidth:true
                    PlainLabel {Layout.fillWidth:true;elide:Text.ElideRight;text:{let found=root.videos.find(v=>v.id===clipRow.modelData);return String(clipRow.index+1)+". "+(found?found.title:qsTr("Unavailable video"))} textFormat:Text.PlainText}
                    Button {objectName:"upClip_"+clipRow.index;text:qsTr("Up");enabled:clipRow.index>0;onClicked:{let a=row.value.slice();let x=a.splice(clipRow.index,1)[0];a.splice(clipRow.index-1,0,x);root.edited(row.key,a)}}
                    Button {objectName:"removeClip_"+clipRow.index;text:qsTr("Remove");onClicked:{let a=row.value.slice();a.splice(clipRow.index,1);root.edited(row.key,a)}}
                }}
            }}
        }
    }
}
