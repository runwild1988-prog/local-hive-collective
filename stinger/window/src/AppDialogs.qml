import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
Item {
    id:root
    signal videoRequested(string url)
    required property var backend
    required property var theme
    property bool rightToLeft:false
    readonly property var app:backend.app
    property var fileDrafts:({})
    readonly property bool hasDraft:skills.dirty||editor.dirty||Object.keys(fileDrafts).length>0
    function rememberDraft(){
        if(!editor.shelf.length)return
        let drafts=Object.assign({},fileDrafts)
        if(editor.dirty)drafts[editor.shelf]={name:noteName.text,text:noteText.text,version:editor.version,original:editor.original,usual:editor.usual}
        else delete drafts[editor.shelf]
        fileDrafts=drafts
    }
    function clearDrafts(){fileDrafts={};editor.clear();skills.clearDraft()}
    function defaults(fields){let v={};for(let f of fields)if(f.value!==undefined)v[f.key]=f.value;return v}
    function openSkills(){skills.show();backend.catalog.refresh()}
    SkillsDialog {id:skills;app:root.app;tools:root.backend.catalog.entries.filter(e=>e.kind==="tool");theme:root.theme;rightToLeft:root.rightToLeft}
    function openSettings(){settings.draft={};settings.dirty=false;settings.open();app.loadSettings()}
    function openFiles(kind){
        rememberDraft();editor.clear();editor.shelf=kind
        const draft=fileDrafts[kind]
        if(draft){editor.version=draft.version;editor.original=draft.original;editor.usual=draft.usual;noteName.text=draft.name;noteText.text=draft.text}
        editor.open();app.loadFiles(kind)
    }
    property string preferredMaker:""
    property string makerNotice:""
    function openMedia(maker){preferredMaker=maker||"";makerNotice="";studioTabs.currentIndex=0;media.draft={};media.open();app.loadMakers()}
    function closeAll(){skills.close();rememberDraft();settings.close();editor.close();media.close();confirmFile.close();settings.draft={};media.draft={}}
    Connections {
        target:root.app
        function onReset(){root.closeAll()}
        function onSettingsLoaded(){let v={};for(let g of root.app.groups)Object.assign(v,root.defaults(g.fields));settings.draft=v;settings.dirty=false}
        function onFilesLoaded(){fileChoice.currentIndex=root.app.files.findIndex(f=>f.name===noteName.text)}
        function onFileSaved(file){editor.choose(file);root.rememberDraft()}
        function onFileDeleted(){editor.clear();root.rememberDraft()}
        function onMakersLoaded(){
            let index=root.app.makers.findIndex(m=>m.what===root.preferredMaker)
            makerChoice.currentIndex=index>=0?index:(!root.preferredMaker&&root.app.makers.length?0:-1);media.select();makerNotice=root.app.makers.length&&root.preferredMaker&&index<0?qsTr("This connection does not offer that maker yet. Choose an available maker below."):"";if(media.visible&&root.preferredMaker==="meme")Qt.callLater(()=>root.app.loadGallery())
        }
        function onMediaFinished(success,text,uncertain){if(success)media.close()}
    }
    StingerDialog {
        id:settings;objectName:"settingsDialog";title:qsTr("Assistant settings");theme:root.theme;rightToLeft:root.rightToLeft
        property var draft:({});property bool dirty:false
        contentItem:ColumnLayout {
            LayoutMirroring.enabled:root.rightToLeft;LayoutMirroring.childrenInherit:true
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("These settings apply to your assistant from the next message.")}
            ScrollView {id:settingsScroll;Layout.fillWidth:true;Layout.fillHeight:true;clip:true;contentWidth:availableWidth
                ColumnLayout {width:settingsScroll.availableWidth;spacing:18
                    Repeater {model:root.app.groups;delegate:ColumnLayout {required property var modelData;Layout.fillWidth:true
                        PlainLabel {text:modelData.title;textFormat:Text.PlainText;font.bold:true;font.pixelSize:20;Layout.fillWidth:true;wrapMode:Text.Wrap}
                        FormFields {Layout.fillWidth:true;fields:modelData.fields;values:settings.draft;enabled:!root.app.working
                            onEdited:(key,value)=>{let v=Object.assign({},settings.draft);v[key]=value;settings.draft=v;settings.dirty=true}
                        }
                    }}
                    Repeater {model:root.app.elsewhere;delegate:PlainLabel {required property var modelData;Layout.fillWidth:true;wrapMode:Text.Wrap;text:modelData.label+": "+String(modelData.value)+" — "+modelData.why;textFormat:Text.PlainText}}
                }
            }
            PlainLabel {objectName:"settingsStatus";Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.app.status;textFormat:Text.PlainText}
            Flow {Layout.fillWidth:true;spacing:8
                ChipButton {appearance:root.theme;objectName:"saveSettings";text:qsTr("Save settings");enabled:!root.app.working&&settings.dirty&&root.app.available;onClicked:root.app.saveSettings(settings.draft)}
                ChipButton {appearance:root.theme;text:qsTr("Load defaults");enabled:!root.app.working&&root.app.groups.length>0;onClicked:{let v=Object.assign({},settings.draft);for(let g of root.app.groups)for(let f of g.fields)if(f.usual!==undefined)v[f.key]=f.usual;settings.draft=v;settings.dirty=true}}
                ChipButton {appearance:root.theme;text:qsTr("Reload");enabled:!root.app.working&&!settings.dirty;onClicked:root.app.loadSettings()}
                ChipButton {appearance:root.theme;objectName:"closeSettings";text:settings.dirty?qsTr("Discard and close"):qsTr("Close");enabled:!root.app.working;onClicked:settings.close()}
            }
        }
    }
    StingerDialog {
        id:editor;objectName:"notesDialog";property string shelf:"";title:shelf==="instructions"?qsTr("Assistant instructions"):qsTr("Assistant notes");theme:root.theme
        property string version:"";property string original:"";property bool usual:false
        property bool dirty:noteText.text!==original || (version.length===0&&noteName.text.length>0)
        function clear(){version="";original="";usual=false;noteName.text="";noteText.text="";fileChoice.currentIndex=-1}
        function choose(file){version=file.version;original=file.text;usual=file.usual;noteName.text=file.name;noteText.text=file.text}
        contentItem:ColumnLayout {
            LayoutMirroring.enabled:root.rightToLeft;LayoutMirroring.childrenInherit:true
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Edit your assistant’s files. Previous versions are backed up. Saved changes apply from the next message.")}
            RowLayout {Layout.fillWidth:true
                PlainComboBox {id:fileChoice;objectName:"noteChoice";Layout.fillWidth:true;model:root.app.files;textRole:"name";enabled:!root.app.working&&!editor.dirty;displayText:currentIndex<0?qsTr("Choose a file"):currentText;onActivated:editor.choose(root.app.files[currentIndex])}
                ChipButton {appearance:root.theme;text:qsTr("New");enabled:!root.app.working&&!editor.dirty;onClicked:editor.clear()}
            }
            TextField {id:noteName;objectName:"noteName";Layout.fillWidth:true;placeholderText:qsTr("File name, ending in .md");enabled:!root.app.working&&editor.version.length===0;maximumLength:62}
            ScrollView {Layout.fillWidth:true;Layout.fillHeight:true
                TextArea {id:noteText;objectName:"noteText";wrapMode:TextEdit.Wrap;textFormat:TextEdit.PlainText;readOnly:root.app.working;Accessible.name:qsTr("File contents")}
            }
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.app.noteSummary;textFormat:Text.PlainText}
            PlainLabel {objectName:"noteStatus";Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.app.status;textFormat:Text.PlainText}
            Flow {Layout.fillWidth:true;spacing:6
                ChipButton {appearance:root.theme;objectName:"saveNote";text:qsTr("Save");enabled:root.app.available&&!root.app.working&&editor.dirty&&noteName.text.length>0;onClicked:root.app.saveFile(noteName.text,noteText.text,editor.version,false)}
                ChipButton {appearance:root.theme;text:qsTr("Reload files");enabled:!root.app.working&&!editor.dirty;onClicked:{editor.clear();root.app.loadFiles(root.app.shelf)}}
                ChipButton {appearance:root.theme;objectName:"restoreNote";text:qsTr("Restore original…");enabled:!root.app.working&&editor.usual&&editor.version.length>0;onClicked:{confirmFile.removing=false;confirmFile.open()}}
                ChipButton {appearance:root.theme;objectName:"deleteNote";text:qsTr("Delete…");enabled:!root.app.working&&editor.version.length>0;onClicked:{confirmFile.removing=true;confirmFile.open()}}
                ChipButton {appearance:root.theme;objectName:"closeNotes";text:editor.dirty?qsTr("Discard and close"):qsTr("Close");enabled:!root.app.working;onClicked:{editor.clear();root.rememberDraft();editor.close()}}
            }
            ChipButton {appearance:root.theme;text:qsTr("Discard draft and reload files");visible:editor.dirty&&!root.app.working;onClicked:{editor.clear();root.rememberDraft();root.app.loadFiles(editor.shelf)}}
        }
    }
    StingerDialog {
        id:confirmFile;property bool removing:false;theme:root.theme;height:260
        title:removing?qsTr("Delete this file?"):qsTr("Restore the original text?")
        contentItem:ColumnLayout {
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:confirmFile.removing?qsTr("Remove %1 from your assistant’s files?").arg(noteName.text):qsTr("Replace %1 and discard this draft with the original text?").arg(noteName.text);textFormat:Text.PlainText}
            RowLayout {
                ChipButton {appearance:root.theme;objectName:"confirmFileChange";text:qsTr("Confirm");onClicked:{confirmFile.close();if(confirmFile.removing)root.app.deleteFile(noteName.text,editor.version);else root.app.saveFile(noteName.text,"",editor.version,true)}}
                ChipButton {appearance:root.theme;text:qsTr("Cancel");onClicked:confirmFile.close()}
            }
        }
    }
    StingerDialog {
        id:media;objectName:"mediaDialog";title:qsTr("Studio");theme:root.theme
        property var draft:({})
        readonly property var fields:makerChoice.currentIndex>=0&&makerChoice.currentIndex<root.app.makers.length?root.app.makers[makerChoice.currentIndex].fields:[]
        function select(){draft=root.defaults(fields)}
        onClosed:root.app.clearWorkspace()
        contentItem:ColumnLayout {
            LayoutMirroring.enabled:root.rightToLeft;LayoutMirroring.childrenInherit:true
            TabBar {id:studioTabs;objectName:"studioTabs";Layout.fillWidth:true;Layout.minimumWidth:0;implicitWidth:0
                contentItem:ListView {model:studioTabs.contentModel;currentIndex:studioTabs.currentIndex;orientation:ListView.Horizontal;interactive:false;clip:true}
                TabButton {width:studioTabs.width/2;text:qsTr("Create")
                    background:Item {Rectangle {anchors.bottom:parent.bottom;width:parent.width;height:2;color:root.theme.accent;visible:studioTabs.currentIndex===0}}
                }
                TabButton {objectName:"studioGalleryTab";width:studioTabs.width/2;text:qsTr("Gallery");onClicked:root.app.loadGallery()
                    background:Item {Rectangle {anchors.bottom:parent.bottom;width:parent.width;height:2;color:root.theme.accent;visible:studioTabs.currentIndex===1}}
                }
            }
            ColumnLayout {visible:studioTabs.currentIndex===0;Layout.fillWidth:true;Layout.fillHeight:true
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.makerNotice||qsTr("Choose a maker and fill in its options. Results stay in your public chat; pictures and videos also appear in Gallery.")}
            PlainComboBox {id:makerChoice;objectName:"makerChoice";Layout.fillWidth:true;model:root.app.makers;textRole:"title";valueRole:"what";enabled:!root.app.working;onActivated:media.select()}
            ScrollView {id:mediaScroll;Layout.minimumWidth:0;implicitWidth:0;Layout.fillWidth:true;Layout.fillHeight:true;clip:true;contentWidth:availableWidth
                FormFields {implicitWidth:0;width:mediaScroll.availableWidth;fields:media.fields;values:media.draft;pictures:root.backend.mediaPictures.concat(root.app.gallery.filter(g=>g.kind==="picture").map(g=>({id:g.id,title:g.prompt||g.chat_title||g.id})));videos:root.backend.mediaVideos.concat(root.app.gallery.filter(g=>g.kind==="video").map(g=>({id:g.id,title:g.prompt||g.chat_title||g.id})));enabled:!root.app.working
                    onEdited:(key,value)=>{let v=Object.assign({},media.draft);v[key]=value;media.draft=v}
                }
            }
            }
            ColumnLayout {visible:studioTabs.currentIndex===1;Layout.fillWidth:true;Layout.fillHeight:true
                PlainLabel {Layout.fillWidth:true;text:qsTr("Your public pictures and videos, newest first.");wrapMode:Text.Wrap}
                ListView {id:gallery;objectName:"studioGallery";Layout.fillWidth:true;Layout.fillHeight:true;clip:true;spacing:6;model:root.app.gallery
                    ScrollBar.vertical:ScrollBar {}
                    delegate:ItemDelegate {required property var modelData;required property int index;width:ListView.view.width
                        text:(modelData.kind==="picture"?qsTr("Picture"):qsTr("Video"))+" · "+(modelData.prompt||modelData.chat_title||new Date(modelData.made*1000).toLocaleString())
                        contentItem:PlainLabel {text:parent.text;textFormat:Text.PlainText;wrapMode:Text.Wrap;maximumLineCount:2;elide:Text.ElideRight;color:root.theme.foreground}
                        enabled:!root.app.working
                        onClicked:{gallery.currentIndex=index;if(modelData.kind==="picture")root.app.galleryPicture(modelData.url);else {media.close();root.videoRequested(modelData.url)}}
                    }
                }
                PlainLabel {Layout.fillWidth:true;visible:root.app.gallery.length===0&&!root.app.working;text:qsTr("No pictures or videos to show yet. Create one to get started.");wrapMode:Text.Wrap}
                Image {objectName:"galleryPreview";Layout.fillWidth:true;Layout.preferredHeight:Math.min(220,media.height*.27);visible:root.app.previewImage.length>0;source:root.app.previewImage;fillMode:Image.PreserveAspectFit;cache:false;asynchronous:true}
                Flow {Layout.fillWidth:true;spacing:8
                    ChipButton {appearance:root.theme;objectName:"copyGalleryPicture";text:qsTr("Copy picture");visible:root.app.previewImage.length>0;onClicked:root.app.copyPreviewPicture()}
                    ChipButton {appearance:root.theme;objectName:"useGalleryPicture";text:qsTr("Edit this picture");visible:root.app.previewImage.length>0;enabled:!root.app.working&&gallery.currentIndex>=0;onClicked:{const row=root.app.gallery[gallery.currentIndex];makerChoice.currentIndex=makerChoice.indexOfValue("change");media.select();let d=Object.assign({},media.draft);d.image=row.id;media.draft=d;studioTabs.currentIndex=0}}
                    ChipButton {appearance:root.theme;text:qsTr("Load more");visible:root.app.galleryMore;enabled:!root.app.working;onClicked:root.app.loadGallery(true)}
                    ChipButton {appearance:root.theme;text:qsTr("Refresh gallery");enabled:!root.app.working;onClicked:root.app.loadGallery()}
                }
            }
            PlainLabel {objectName:"studioProgress";Layout.fillWidth:true;wrapMode:Text.Wrap;visible:root.backend.busy;text:root.backend.status;textFormat:Text.PlainText}
            ProgressBar {Layout.fillWidth:true;visible:root.backend.busy;indeterminate:true}
            PlainLabel {objectName:"mediaStatus";Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.app.status;textFormat:Text.PlainText}
            Flow {Layout.fillWidth:true;spacing:8
                ChipButton {appearance:root.theme;objectName:"attachReference";flat:true;visible:studioTabs.currentIndex===0&&media.fields.some(f=>f.type==="image"&&Object.keys(f.only||{}).every(k=>f.only[k].indexOf(media.draft[k])>=0));text:qsTr("Attach reference picture");enabled:!root.app.working&&!root.backend.controls.working;onClicked:root.backend.controls.chooseFile()}
                ChipButton {appearance:root.theme;main:true;ink:root.theme.accentForeground;id:createMedia;visible:studioTabs.currentIndex===0;objectName:"makeMedia";highlighted:true;Material.roundedScale:root.theme.radius;text:qsTr("Create");enabled:root.app.available&&!root.app.working&&!root.backend.busy&&!root.backend.controls.working&&makerChoice.currentIndex>=0;onClicked:root.backend.makeMedia(makerChoice.currentValue,media.draft)
                    background:Rectangle {implicitWidth:100;implicitHeight:40;radius:Math.min(4,root.theme.radius);color:createMedia.enabled?root.theme.accent:root.theme.colors.selection;opacity:createMedia.down?.8:1}
                    contentItem:PlainLabel {text:createMedia.text;color:createMedia.enabled?root.theme.accentForeground:root.theme.foreground;opacity:createMedia.enabled?1:.5;horizontalAlignment:Text.AlignHCenter;verticalAlignment:Text.AlignVCenter}
                }
                ChipButton {visible:studioTabs.currentIndex===0;appearance:root.theme;flat:true;text:qsTr("Refresh options");enabled:!root.app.working;onClicked:root.app.loadMakers()}
                ChipButton {appearance:root.theme;objectName:"stopStudio";visible:root.backend.busy;text:qsTr("Stop generation");onClicked:root.backend.stop()}
                ChipButton {appearance:root.theme;objectName:"closeMedia";text:qsTr("Close");enabled:!root.app.working;onClicked:media.close()}
            }
        }
    }
}
