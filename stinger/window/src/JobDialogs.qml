import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: root
    required property var backend
    required property var theme
    required property bool rightToLeft
    readonly property var jobs: backend.jobs
    readonly property bool hasDraft: repeatInstruction.text.length>0 || replyText.text.length>0
    function clearDrafts() { repeatInstruction.clear(); repeatWhen.clear(); replyText.clear(); jobs.cancel() }
    function closeAll() { repeatsDialog.close(); repeatConfirm.close(); repeatAction.close(); replyDialog.close(); checklistDialog.close(); jobs.cancel() }
    function showChecklist(id, instruction) { checklistDialog.taskId=id; checklistDialog.taskTitle=instruction; jobs.clearChecklist(); checklistDialog.open(); jobs.readChecklist(id) }
    function openRepeats() { repeatsDialog.open(); jobs.refresh() }
    function answer(id, instruction) { replyDialog.taskId=id; replyDialog.taskTitle=instruction; replyText.clear(); jobs.clearStatus(); replyDialog.open() }
    Connections {
        target: root.jobs
        function onPrepared() { if(root.jobs.available)repeatConfirm.open() }
        function onSaved() { repeatConfirm.close(); repeatInstruction.clear(); repeatWhen.clear() }
        function onReplied() { replyDialog.close(); replyText.clear() }
        function onChanged() { if(!root.jobs.available)root.closeAll() }
    }
    Dialog {
        id:checklistDialog;objectName:"checklistDialog";focus:true;modal:true;anchors.centerIn:Overlay.overlay
        property string taskId:""
        property string taskTitle:""
        readonly property var checklistData:root.jobs.checklist
        width:Math.min(root.width-24,640);height:Math.min(root.height-24,720)
        title:qsTr("Job checklist");standardButtons:Dialog.Close
        Material.theme:root.theme.light?Material.Light:Material.Dark
        Material.foreground:root.theme.foreground;Material.background:root.theme.background;Material.accent:root.theme.accent
        background:Rectangle {color:root.theme.background;radius:root.theme.radius;border.color:root.theme.neon===true?root.theme.accent:root.theme.foreground}
        Overlay.modal:Rectangle {color:root.theme.neon===true?"#c00a0814":root.Material.backgroundDimColor}
        onClosed:{taskId="";taskTitle="";root.jobs.clearChecklist()}
        Timer {interval:5000;repeat:true;running:checklistDialog.visible && root.jobs.available;onTriggered:root.jobs.readChecklist(checklistDialog.taskId)}
        contentItem:ColumnLayout {
            LayoutMirroring.enabled:root.rightToLeft;LayoutMirroring.childrenInherit:true
            PlainLabel {Layout.fillWidth:true;maximumLineCount:3;elide:Text.ElideRight;wrapMode:Text.Wrap;textFormat:Text.PlainText;text:checklistDialog.taskTitle;font.bold:true}
            PlainLabel {objectName:"checklistSummary";Layout.fillWidth:true;wrapMode:Text.Wrap;text:checklistDialog.checklistData.job ? qsTr("%1 of %2 items done · %3 steps").arg(checklistDialog.checklistData.done).arg(checklistDialog.checklistData.total).arg(checklistDialog.checklistData.steps.length) : ""}
            ProgressBar {objectName:"checklistProgress";Layout.fillWidth:true;visible:checklistDialog.checklistData.total>0;from:0;to:Math.max(1,checklistDialog.checklistData.total||0);value:checklistDialog.checklistData.done||0}
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;visible:checklistDialog.checklistData.stuck>0;text:qsTr("%1 consecutive steps with no new items checked. See the task’s status for any request for your help.").arg(checklistDialog.checklistData.stuck||0)}
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("The job checklist is shared across this job’s steps. Checked items include the assistant’s reported checks; review the report before relying on the result.")}
            PlainLabel {objectName:"checklistEmpty";Layout.fillWidth:true;wrapMode:Text.Wrap;visible:checklistDialog.checklistData.job!==undefined && checklistDialog.checklistData.total===0;text:qsTr("The assistant has not created a checklist for this job yet.")}
            ListView {
                objectName:"checklistItems";Layout.fillWidth:true;Layout.fillHeight:true;clip:true;spacing:14
                model:checklistDialog.checklistData.items||[]
                ScrollBar.vertical:ScrollBar {}
                delegate:Column {
                    required property var modelData
                    width:ListView.view.width-16;spacing:4
                    PlainLabel {width:parent.width;wrapMode:Text.Wrap;textFormat:Text.PlainText;text:(parent.modelData.done?"✓ ":"○ ")+parent.modelData.n+". "+parent.modelData.text;font.bold:true}
                    PlainLabel {width:parent.width;visible:parent.modelData.how.length>0;wrapMode:Text.Wrap;textFormat:Text.PlainText;text:qsTr("Checked: %1").arg(parent.modelData.how);opacity:.8}
                }
            }
            PlainLabel {objectName:"checklistStatus";Layout.fillWidth:true;wrapMode:Text.Wrap;textFormat:Text.PlainText;text:root.jobs.status}
            Button {objectName:"refreshChecklist";text:qsTr("Refresh");enabled:root.jobs.available&&!root.jobs.busy;onClicked:root.jobs.readChecklist(checklistDialog.taskId)}
        }
    }
    Dialog {
        Overlay.modal:Rectangle {color:root.theme.neon===true?"#c00a0814":root.Material.backgroundDimColor}
        id: repeatsDialog; objectName:"repeatsDialog"; focus:true; modal:true; anchors.centerIn:Overlay.overlay
        width: Math.min(root.width-24,640); height:Math.min(root.height-24,720)
        title:qsTr("Repeating jobs"); standardButtons:Dialog.Close
        Material.theme:root.theme.light?Material.Light:Material.Dark
        Material.foreground:root.theme.foreground; Material.background:root.theme.background; Material.accent:root.theme.accent
        background:Rectangle {color:root.theme.background;radius:root.theme.radius;border.color:root.theme.neon===true?root.theme.accent:root.theme.foreground}
        contentItem:ColumnLayout {
            LayoutMirroring.enabled:root.rightToLeft;LayoutMirroring.childrenInherit:true
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Public jobs run independently of chat, using this PC’s local time. The worker must be running. Review the schedule before saving.")}
            ScrollView {Layout.fillWidth:true;Layout.preferredHeight:90
                TextArea {id:repeatInstruction;objectName:"repeatInstruction";placeholderText:qsTr("What should the assistant do each time?");wrapMode:TextEdit.Wrap;textFormat:TextEdit.PlainText}
            }
            PlainComboBox {id:repeatScope;objectName:"repeatScope";Layout.fillWidth:true;model:[qsTr("Read local files only"),qsTr("Work in a separate task folder"),qsTr("Research the web only"),qsTr("Make pictures and short videos")]}
            PlainLabel {visible:repeatScope.currentIndex===3;Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Public pictures and short videos are saved in this task’s folder. This may use the graphics card.")}
            TextField {id:repeatWhen;objectName:"repeatWhen";Layout.fillWidth:true;maximumLength:100;placeholderText:qsTr("When? For example, weekdays at 8 or every 3 hours")}
            RowLayout {
                ChipButton {appearance:root.theme;objectName:"reviewRepeat";text:qsTr("Review schedule");enabled:root.jobs.available&&!root.jobs.busy;onClicked:root.jobs.prepare(repeatInstruction.text,["read-only","workspace","research","pictures"][repeatScope.currentIndex],repeatWhen.text)}
                ChipButton {appearance:root.theme;text:qsTr("Refresh");enabled:!root.jobs.busy;onClicked:root.jobs.refresh()}
            }
            PlainLabel {objectName:"repeatStatus";Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.jobs.status;textFormat:Text.PlainText}
            PlainLabel {visible:root.jobs.repeats.length===0;Layout.fillWidth:true;text:qsTr("No repeating jobs yet.")}
            ListView {
                objectName:"repeatsList";Layout.fillWidth:true;Layout.fillHeight:true;clip:true;spacing:16;model:root.jobs.repeats
                ScrollBar.vertical:ScrollBar{}
                delegate:Column {
                    id:row;required property var modelData;width:ListView.view.width-16;spacing:4
                    PlainLabel {width:parent.width;wrapMode:Text.Wrap;text:row.modelData.instruction;textFormat:Text.PlainText;font.bold:true}
                    PlainLabel {width:parent.width;wrapMode:Text.Wrap;text:row.modelData.when+" · "+row.modelData.scope;textFormat:Text.PlainText}
                    PlainLabel {width:parent.width;wrapMode:Text.Wrap;visible:!!row.modelData.paused;text:qsTr("Paused: %1").arg(row.modelData.paused);textFormat:Text.PlainText}
                    Row {
                        spacing:8
                        ChipButton {appearance:root.theme;objectName:"removeRepeat";text:qsTr("Remove…");enabled:!root.jobs.busy;onClicked:{repeatAction.jobId=row.modelData.id;repeatAction.resuming=false;repeatAction.open()}}
                        ChipButton {appearance:root.theme;objectName:"resumeRepeat";text:qsTr("Resume…");visible:!!row.modelData.paused;enabled:!root.jobs.busy;onClicked:{repeatAction.jobId=row.modelData.id;repeatAction.resuming=true;repeatAction.open()}}
                    }
                }
            }
        }
    }
    Dialog {
        Overlay.modal:Rectangle {color:root.theme.neon===true?"#c00a0814":root.Material.backgroundDimColor}
        id:repeatConfirm;objectName:"repeatConfirm";focus:true;modal:true;anchors.centerIn:Overlay.overlay
        width:Math.min(root.width-32,560);height:Math.min(root.height-32,460);title:qsTr("Add this repeating job?")
        closePolicy:Popup.NoAutoClose
        Material.theme:root.theme.light?Material.Light:Material.Dark
        Material.foreground:root.theme.foreground;Material.accent:root.theme.accent
        background:Rectangle {color:root.theme.background;radius:root.theme.radius;border.color:root.theme.neon===true?root.theme.accent:root.theme.foreground}
        contentItem:ColumnLayout {
            LayoutMirroring.enabled:root.rightToLeft;LayoutMirroring.childrenInherit:true
            ScrollView {Layout.fillWidth:true;Layout.fillHeight:true;TextArea {objectName:"repeatPreview";text:root.jobs.preview;readOnly:true;wrapMode:TextEdit.Wrap;textFormat:TextEdit.PlainText}}
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("This will keep scheduling public work until removed. Removing it does not stop a task already started.")}
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.jobs.status;textFormat:Text.PlainText}
            RowLayout {
                ChipButton {appearance:root.theme;objectName:"confirmRepeat";text:qsTr("Add repeating job");enabled:root.jobs.available&&!root.jobs.busy&&root.jobs.preview.length>0;onClicked:root.jobs.confirm()}
                ChipButton {appearance:root.theme;objectName:"cancelRepeat";text:qsTr("Cancel");enabled:!root.jobs.busy;onClicked:{root.jobs.cancel();repeatConfirm.close()}}
            }
        }
    }
    Dialog {
        Overlay.modal:Rectangle {color:root.theme.neon===true?"#c00a0814":root.Material.backgroundDimColor}
        id:repeatAction;objectName:"repeatAction";property string jobId:"";property bool resuming:false
        focus:true;modal:true;anchors.centerIn:Overlay.overlay;width:Math.min(root.width-32,520);height:260
        title:resuming?qsTr("Resume repeating job?"):qsTr("Remove repeating job?");standardButtons:Dialog.Yes|Dialog.Cancel
        Material.theme:root.theme.light?Material.Light:Material.Dark
        Material.foreground:root.theme.foreground;Material.accent:root.theme.accent
        background:Rectangle {color:root.theme.background;radius:root.theme.radius;border.color:root.theme.neon===true?root.theme.accent:root.theme.foreground}
        contentItem:PlainLabel {wrapMode:Text.Wrap;text:repeatAction.resuming?qsTr("This lets the worker schedule future runs again."):qsTr("Future runs will stop. Any task already started stays on the task list.");textFormat:Text.PlainText}
        onAccepted:{if(resuming)root.jobs.resume(jobId);else root.jobs.remove(jobId)}
    }
    Dialog {
        Overlay.modal:Rectangle {color:root.theme.neon===true?"#c00a0814":root.Material.backgroundDimColor}
        id:replyDialog;objectName:"jobReplyDialog";property string taskId:"";property string taskTitle:""
        focus:true;modal:true;anchors.centerIn:Overlay.overlay;width:Math.min(root.width-24,640);height:Math.min(root.height-24,540)
        title:qsTr("Answer or follow up");closePolicy:Popup.NoAutoClose
        Material.theme:root.theme.light?Material.Light:Material.Dark
        Material.foreground:root.theme.foreground;Material.accent:root.theme.accent
        background:Rectangle {color:root.theme.background;radius:root.theme.radius;border.color:root.theme.neon===true?root.theme.accent:root.theme.foreground}
        onOpened:replyText.forceActiveFocus()
        contentItem:ColumnLayout {
            LayoutMirroring.enabled:root.rightToLeft;LayoutMirroring.childrenInherit:true
            PlainLabel {Layout.fillWidth:true;maximumLineCount:3;elide:Text.ElideRight;wrapMode:Text.Wrap;text:replyDialog.taskTitle;textFormat:Text.PlainText}
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("The assistant will continue in a new task with the earlier report and available files, keeping the same access scope. The earlier result is kept.")}
            ScrollView {Layout.fillWidth:true;Layout.fillHeight:true
                TextArea {id:replyText;objectName:"jobReplyText";placeholderText:qsTr("Your answer or next instruction…");wrapMode:TextEdit.Wrap;textFormat:TextEdit.PlainText}
            }
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.jobs.status;textFormat:Text.PlainText}
            RowLayout {
                ChipButton {appearance:root.theme;objectName:"sendJobReply";text:qsTr("Send answer");enabled:root.jobs.available&&!root.jobs.busy&&replyText.text.trim().length>0;onClicked:root.jobs.reply(replyDialog.taskId,replyText.text)}
                ChipButton {appearance:root.theme;objectName:"cancelJobReply";text:qsTr("Cancel");enabled:!root.jobs.busy;onClicked:replyDialog.close()}
            }
        }
    }
}
