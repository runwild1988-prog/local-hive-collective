import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
ColumnLayout {
    id:root
    required property var joker
    required property var library
    required property var theme
    property string savedId:""
    property int absurd:0
    property var preview:({})
    property bool revealed:false
    property int progress:0
    readonly property var recipe:({kind:["loading","quiz","reveal"][kind.currentIndex],title:title.text,setup:setup.text,reveal:reveal.text,absurd:absurd})
    function preset(index){
        savedId="";absurd=0;kind.currentIndex=index
        title.text=[qsTr("Your upgrade is almost ready"),qsTr("Discover your secret superpower"),qsTr("An extremely important announcement")][index]
        setup.text=[qsTr("Our highly qualified loading committee is working on it."),qsTr("A very unscientific quiz with a very silly result."),qsTr("The council has gathered. The snacks are ready.")][index]
        reveal.text=[qsTr("Just kidding. Your upgrade is a well-deserved snack break."),qsTr("Your superpower is turning five minutes into a two-hour nap."),qsTr("You have been promoted to Chief Biscuit Officer.")][index]
    }
    function choose(page){savedId=page.id;kind.currentIndex=["loading","quiz","reveal"].indexOf(page.kind);title.text=page.title;setup.text=page.setup;reveal.text=page.reveal;absurd=page.absurd||0}
    function showPreview(){preview=Object.assign({},recipe);revealed=false;progress=0;previewDialog.open()}
    function closePreview(){previewDialog.close();removeDialog.close()}
    function clear(){previewDialog.close();preview={};preset(0)}
    Component.onCompleted:preset(0)
    PlainLabel {Layout.fillWidth:true;text:qsTr("Make a playful page. Preview it here, save it in My gags, or export an offline HTML file to share.");wrapMode:Text.Wrap}
    ScrollView {id:scroll;Layout.fillWidth:true;Layout.fillHeight:true;clip:true;contentWidth:availableWidth
        ColumnLayout {width:scroll.availableWidth;spacing:8
            PlainLabel {text:qsTr("Template")}
            PlainComboBox {id:kind;objectName:"gagKind";Layout.fillWidth:true;model:[qsTr("Complaining loading bar"),qsTr("Absurd personality quiz"),qsTr("Dramatic party reveal")];onActivated:root.preset(currentIndex)}
            PlainLabel {text:qsTr("Title")}
            TextField {id:title;objectName:"gagTitle";Layout.fillWidth:true;maximumLength:80;Accessible.name:qsTr("Gag title")}
            PlainLabel {text:qsTr("Setup")}
            TextArea {id:setup;objectName:"gagSetup";Layout.fillWidth:true;wrapMode:TextEdit.Wrap;textFormat:TextEdit.PlainText;selectByMouse:true;Accessible.name:qsTr("Gag setup")}
            PlainLabel {text:qsTr("The reveal")}
            TextArea {id:reveal;objectName:"gagReveal";Layout.fillWidth:true;wrapMode:TextEdit.Wrap;textFormat:TextEdit.PlainText;selectByMouse:true;Accessible.name:qsTr("Joke reveal")}
            RowLayout {
                GlowButton {appearance:root.theme;reducedMotion:true;objectName:"gagAbsurd";text:qsTr("Make it more absurd");onClicked:root.absurd=(root.absurd+1)%3}
                PlainLabel {text:[qsTr("Mild"),qsTr("Silly"),qsTr("Cosmic")][root.absurd]}
            }
            PlainLabel {Layout.fillWidth:true;text:qsTr("Absurdity changes the loading commentary or reveal button. Your writing stays yours.");wrapMode:Text.Wrap;font.pixelSize:12}
            PlainLabel {text:qsTr("MY GAGS");font.bold:true;topPadding:12}
            PlainLabel {visible:root.library.pages.length===0;text:qsTr("Your saved creations will appear here.");wrapMode:Text.Wrap;Layout.fillWidth:true}
            Repeater {model:root.library.pages;delegate:RowLayout {
                required property var modelData
                Layout.fillWidth:true
                PlainLabel {Layout.fillWidth:true;Layout.minimumWidth:0;text:modelData.title;textFormat:Text.PlainText;elide:Text.ElideRight}
                GlowButton {appearance:root.theme;reducedMotion:true;objectName:"editGag";text:qsTr("Edit");onClicked:root.choose(modelData)}
                GlowButton {appearance:root.theme;reducedMotion:true;objectName:"removeGag";text:qsTr("Remove…");onClicked:{removeDialog.fromAssistant=false;removeDialog.gag=modelData;removeDialog.open()}}
            }}
            PlainLabel {objectName:"assistantGagsHeading";visible:root.joker.available;text:qsTr("MADE BY YOUR ASSISTANT");font.bold:true;topPadding:12}
            PlainLabel {objectName:"assistantGagsHelp";visible:root.joker.available;Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Ask in chat for a custom gag page. Those pages appear here and open in your browser.")}
            Repeater {model:root.joker.available?root.joker.pages:[];delegate:ColumnLayout {
                required property var modelData
                Layout.fillWidth:true
                PlainLabel {Layout.fillWidth:true;text:modelData.title;textFormat:Text.PlainText;wrapMode:Text.Wrap}
                Flow {Layout.fillWidth:true;spacing:6
                    GlowButton {appearance:root.theme;reducedMotion:true;objectName:"openAssistantGag";text:qsTr("Open");onClicked:root.joker.openPage(modelData.id)}
                    GlowButton {appearance:root.theme;reducedMotion:true;text:qsTr("Download HTML");onClicked:root.joker.openPage(modelData.id,true)}
                    GlowButton {appearance:root.theme;reducedMotion:true;text:qsTr("Remove…");enabled:!root.joker.working;onClicked:{removeDialog.fromAssistant=true;removeDialog.gag=modelData;removeDialog.open()}}
                }
            }}
        }
    }
            Flow {Layout.fillWidth:true;spacing:6
                GlowButton {appearance:root.theme;reducedMotion:true;objectName:"previewGag";text:qsTr("Preview");onClicked:root.showPreview()}
                GlowButton {appearance:root.theme;reducedMotion:true;objectName:"saveGag";text:root.savedId?qsTr("Save changes"):qsTr("Save gag");onClicked:{let id=root.library.save(root.recipe,root.savedId);if(id)root.savedId=id}}
                GlowButton {appearance:root.theme;reducedMotion:true;objectName:"exportGag";text:qsTr("Export HTML…");onClicked:root.library.exportPage(root.recipe)}
                GlowButton {appearance:root.theme;reducedMotion:true;text:qsTr("Reset to template");onClicked:root.preset(kind.currentIndex)}
            }
    PlainLabel {objectName:"gagStatus";Layout.fillWidth:true;text:root.library.status;textFormat:Text.PlainText;wrapMode:Text.Wrap}
    StingerDialog {
        id:previewDialog;objectName:"gagPreview";title:qsTr("Gag preview");theme:root.theme
        closePolicy:Popup.NoAutoClose
        onClosed:{root.preview={};root.revealed=false}
        contentItem:ColumnLayout {
            Keys.onEscapePressed:root.revealed=true
            ScrollView {id:previewScroll;Layout.fillWidth:true;Layout.fillHeight:true;clip:true;contentWidth:availableWidth
                ColumnLayout {width:previewScroll.availableWidth;spacing:16
                    PlainLabel {Layout.fillWidth:true;text:root.preview.title||"";font.pixelSize:30;font.bold:true;textFormat:Text.PlainText;wrapMode:Text.Wrap}
                    PlainLabel {Layout.fillWidth:true;text:root.preview.setup||"";textFormat:Text.PlainText;wrapMode:Text.Wrap}
                    ColumnLayout {visible:!root.revealed&&root.preview.kind==="loading";Layout.fillWidth:true
                        ProgressBar {Layout.fillWidth:true;from:0;to:100;value:root.progress;Accessible.name:qsTr("Comically slow progress")}
                        PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.progress===99?qsTr("99%. The final percent has gone on holiday."):[qsTr("Consulting the loading committee…"),qsTr("Teaching a potato to calculate…"),qsTr("Negotiating with a tiny moon accountant…")][root.preview.absurd||0]}
                    }
                    ColumnLayout {visible:!root.revealed&&root.preview.kind==="quiz";Layout.fillWidth:true
                        PlainLabel {Layout.fillWidth:true;text:qsTr("Choose your secret superpower:");wrapMode:Text.Wrap}
                        Repeater {model:[qsTr("Finding snacks"),qsTr("Talking to houseplants"),qsTr("Expert napping")];delegate:GlowButton {appearance:root.theme;reducedMotion:true;required property string modelData;text:modelData;onClicked:root.revealed=true}}
                    }
                    GlowButton {appearance:root.theme;reducedMotion:true;visible:!root.revealed&&root.preview.kind==="reveal";text:[qsTr("Open the dramatic reveal"),qsTr("Consult the confetti council"),qsTr("Release the cosmic party goose")][root.preview.absurd||0];onClicked:root.revealed=true;Layout.maximumWidth:parent.width;contentItem:PlainLabel {text:parent.text;wrapMode:Text.Wrap;horizontalAlignment:Text.AlignHCenter}}
                    PlainLabel {objectName:"gagAnswer";visible:root.revealed;Layout.fillWidth:true;text:root.preview.reveal||"";textFormat:Text.PlainText;wrapMode:Text.Wrap;color:root.theme.accent;font.pixelSize:23}
                }
            }
            Flow {Layout.fillWidth:true;spacing:6
                GlowButton {appearance:root.theme;reducedMotion:true;objectName:"revealGag";text:qsTr("Reveal joke");enabled:!root.revealed;onClicked:root.revealed=true}
                GlowButton {appearance:root.theme;reducedMotion:true;text:qsTr("Start over");onClicked:{root.revealed=false;root.progress=0}}
                GlowButton {appearance:root.theme;reducedMotion:true;text:qsTr("Browser preview");onClicked:root.library.previewPage(root.preview)}
                GlowButton {appearance:root.theme;reducedMotion:true;objectName:"exitGag";text:qsTr("Exit preview");onClicked:previewDialog.close()}
            }
        }
        Shortcut {enabled:previewDialog.visible;sequence:"Escape";onActivated:root.revealed=true}
        Timer {interval:400;repeat:true;running:previewDialog.visible&&!root.revealed&&root.preview.kind==="loading"&&root.progress<99;onTriggered:root.progress=Math.min(99,root.progress+11)}
    }
    StingerDialog {id:removeDialog;theme:root.theme;title:qsTr("Remove saved gag?");height:260;property var gag:({});property bool fromAssistant:false
        contentItem:ColumnLayout {
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:removeDialog.gag.title||"";textFormat:Text.PlainText}
            RowLayout {
                GlowButton {appearance:root.theme;reducedMotion:true;objectName:"confirmRemoveGag";text:qsTr("Remove");onClicked:{if(removeDialog.fromAssistant)root.joker.removePage(removeDialog.gag.id);else if(root.library.remove(removeDialog.gag.id)&&root.savedId===removeDialog.gag.id)root.savedId="";removeDialog.close()}}
                GlowButton {appearance:root.theme;reducedMotion:true;text:qsTr("Cancel");onClicked:removeDialog.close()}
            }
        }
    }
    Connections {target:root.library;function onChanged(){if(!root.library.available){removeDialog.close();root.clear()}}}
}
