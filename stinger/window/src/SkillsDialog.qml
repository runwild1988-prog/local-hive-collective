import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
StingerDialog {
    id:root;objectName:"skillsDialog";title:editing?(editingId.length?qsTr("Edit skill"):qsTr("Make a skill")):qsTr("Skills")
    required property var app
    property var tools:[]
    property bool editing:false
    property string editingId:""
    property string original:""
    property string removeId:""
    property string removeTitle:""
    readonly property string draft:JSON.stringify([skillTitle.text,skillWhen.text,skillText.text,skillNeeds.text])
    readonly property bool dirty:editing&&draft!==original
    readonly property bool canChange:app.available&&app.skillsReady&&!app.working
    function clearDraft(){editing=false;editingId="";skillTitle.text="";skillWhen.text="";skillText.text="";skillNeeds.text="";original=draft}
    function edit(row){
        app.clearStatus();
        editingId=row?row.id:"";skillTitle.text=row?row.title:"";skillWhen.text=row?row.when:"";skillText.text=row?row.text:"";skillNeeds.text=row?(row.needs||[]).join(", "):"";original=draft;editing=true
    }
    function show(){open();app.loadSkills()}
    onClosed:confirmRemove.close()
    Connections {target:root.app;function onSkillSaved(){root.clearDraft()}}
    contentItem:ColumnLayout {
        LayoutMirroring.enabled:root.rightToLeft;LayoutMirroring.childrenInherit:true
        PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("A skill is reusable advice for a kind of job. Switch it on to let your assistant use it. Skills do not change your tool permissions.")}
        ColumnLayout {visible:!root.editing;Layout.fillWidth:true;Layout.fillHeight:true
            RowLayout {Layout.fillWidth:true
                ChipButton {objectName:"newSkill";appearance:root.theme;text:qsTr("Make a skill");enabled:root.canChange&&root.app.canMakeSkills;onClicked:root.edit(null)}
                ChipButton {objectName:"reloadSkills";appearance:root.theme;text:qsTr("Reload");enabled:root.app.available&&!root.app.working;onClicked:root.app.loadSkills()}
            }
            PlainLabel {visible:root.app.skillsReady&&!root.app.canMakeSkills;Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Creating skills is not available on this connection.")}
            ListView {id:skillList;objectName:"skillsList";Layout.fillWidth:true;Layout.fillHeight:true;clip:true;spacing:12;model:root.app.skills
                ScrollBar.vertical:ScrollBar {}
                delegate:ColumnLayout {
                    id:entry;required property var modelData;required property int index;width:ListView.view.width;spacing:4
                    RowLayout {Layout.fillWidth:true
                        PlainLabel {Layout.fillWidth:true;text:entry.modelData.title;textFormat:Text.PlainText;font.bold:true;wrapMode:Text.Wrap}
                        Switch {objectName:"skillSwitch_"+entry.modelData.id;checked:entry.modelData.on;enabled:root.canChange;Accessible.name:qsTr("Enable %1").arg(entry.modelData.title)
                            onClicked:{const requested=checked;checked=Qt.binding(()=>entry.modelData.on);root.app.setSkillEnabled(entry.modelData.id,requested)}
                        }
                    }
                    PlainLabel {Layout.fillWidth:true;text:entry.modelData.when;textFormat:Text.PlainText;wrapMode:Text.Wrap}
                    PlainLabel {Layout.fillWidth:true;text:(entry.modelData.mine?qsTr("Made here"):qsTr("Built-in"))+" · "+(entry.modelData.ready?qsTr("Ready"):entry.modelData.why||qsTr("Unavailable"));textFormat:Text.PlainText;wrapMode:Text.Wrap;color:root.theme.colors.muted||root.theme.foreground}
                    PlainLabel {Layout.fillWidth:true;visible:entry.modelData.needs.length>0;text:qsTr("Tools: %1").arg(entry.modelData.needs.join(", "));textFormat:Text.PlainText;wrapMode:Text.Wrap}
                    RowLayout {visible:entry.modelData.mine
                        ChipButton {objectName:"editSkill_"+entry.modelData.id;appearance:root.theme;text:qsTr("Edit");enabled:root.canChange&&root.app.canMakeSkills;onClicked:root.edit(entry.modelData)}
                        ChipButton {objectName:"removeSkill_"+entry.modelData.id;appearance:root.theme;text:qsTr("Remove…");enabled:root.canChange&&root.app.canMakeSkills;onClicked:{root.removeId=entry.modelData.id;root.removeTitle=entry.modelData.title;confirmRemove.open()}}
                    }
                    Rectangle {Layout.fillWidth:true;height:1;color:root.theme.colors.selection}
                }
            }
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;visible:root.app.skillsReady&&root.app.skills.length===0;text:qsTr("No skills yet. Make one to teach your assistant a repeatable way to work.")}
        }
        ColumnLayout {visible:root.editing;Layout.fillWidth:true;Layout.fillHeight:true
            ScrollView {id:skillEditorScroll;objectName:"skillEditorScroll";Layout.fillWidth:true;Layout.fillHeight:true;Layout.minimumWidth:0;Layout.minimumHeight:0;implicitHeight:0;contentWidth:availableWidth;clip:true
            ColumnLayout {width:skillEditorScroll.availableWidth
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Give it a title, explain when to use it, then write the steps and how to check the result. Start with one small, repeatable job.")}
            TextField {id:skillTitle;objectName:"skillTitle";Layout.fillWidth:true;placeholderText:qsTr("Title (3–60 characters)");maximumLength:60;readOnly:root.app.working||root.editingId.length>0;Accessible.name:placeholderText}
            TextField {id:skillWhen;objectName:"skillWhen";Layout.fillWidth:true;placeholderText:qsTr("When should this skill be used?");maximumLength:200;readOnly:root.app.working;Accessible.name:placeholderText}
            TextField {id:skillNeeds;objectName:"skillNeeds";Layout.fillWidth:true;placeholderText:qsTr("Required tool names, separated by commas (optional)");maximumLength:2000;readOnly:root.app.working;Accessible.name:placeholderText}
            RowLayout {Layout.fillWidth:true;visible:root.tools.length>0
                PlainComboBox {id:toolChoice;objectName:"skillToolChoice";Layout.fillWidth:true;Layout.minimumWidth:0;model:root.tools;textRole:"name";valueRole:"toolId";enabled:!root.app.working;Accessible.name:qsTr("Tool to require")}
                ChipButton {objectName:"addSkillTool";appearance:root.theme;text:qsTr("Add tool");enabled:!root.app.working&&toolChoice.currentIndex>=0;onClicked:{let names=skillNeeds.text.split(",").map(n=>n.trim()).filter(n=>n.length);if(names.indexOf(toolChoice.currentValue)<0)names.push(toolChoice.currentValue);skillNeeds.text=names.join(", ")}}
            }
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Choose only tools the skill needs. Leave this blank if no tools are required.")}
                TextArea {Layout.fillWidth:true;Layout.preferredHeight:Math.max(220,contentHeight+topPadding+bottomPadding);id:skillText;objectName:"skillText";textFormat:TextEdit.PlainText;wrapMode:TextEdit.Wrap;readOnly:root.app.working;selectByMouse:true;placeholderText:qsTr("Instructions: steps, examples, and a final check");Accessible.name:qsTr("Skill instructions")}
            }
            }
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("%1 / 6,000 characters · Stored locally when saved").arg(skillText.length)}
            Flow {Layout.fillWidth:true;spacing:8
                ChipButton {objectName:"saveSkill";appearance:root.theme;text:qsTr("Save skill");enabled:root.canChange&&root.app.canMakeSkills&&root.dirty&&skillTitle.text.trim().length>=3&&skillWhen.text.trim().length>=5&&skillText.text.trim().length>=20&&skillText.length<=6000;onClicked:root.app.saveSkill(root.editingId,skillTitle.text,skillWhen.text,skillText.text,skillNeeds.text)}
                ChipButton {objectName:"discardSkill";appearance:root.theme;text:root.dirty?qsTr("Discard draft"):qsTr("Back to skills");enabled:!root.app.working;onClicked:root.clearDraft()}
            }
        }
        PlainLabel {objectName:"skillsStatus";Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.app.status;textFormat:Text.PlainText}
        ChipButton {objectName:"recoverSkills";appearance:root.theme;visible:root.editing&&!root.app.skillsReady;text:qsTr("Reload skill list and keep draft");enabled:root.app.available&&!root.app.working;onClicked:root.app.loadSkills()}
        ChipButton {objectName:"closeSkills";appearance:root.theme;text:root.dirty?qsTr("Close and keep draft"):qsTr("Close");enabled:!root.app.working;onClicked:root.close()}
    }
    StingerDialog {
        id:confirmRemove;objectName:"confirmRemoveSkill";theme:root.theme;title:qsTr("Remove this skill?");height:250
        contentItem:ColumnLayout {
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Remove %1? A backup copy is kept on this computer. Built-in skills cannot be removed.").arg(root.removeTitle);textFormat:Text.PlainText}
            Flow {Layout.fillWidth:true;spacing:8
                ChipButton {objectName:"confirmSkillRemoval";appearance:root.theme;text:qsTr("Remove skill");enabled:root.canChange;onClicked:{confirmRemove.close();root.app.removeSkill(root.removeId)}}
                ChipButton {objectName:"cancelSkillRemoval";appearance:root.theme;text:qsTr("Cancel");onClicked:confirmRemove.close()}
            }
        }
    }
}
