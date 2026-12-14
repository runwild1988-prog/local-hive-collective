import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
StingerDialog {
    id:root
    required property var backend
    signal studioRequested(string maker)
    title:qsTr("Joker Prank Lab")
    property string message:""
    function hasFeature(name){return !backend.releaseBuild || backend.capabilities[name]===true}
    readonly property int tabCount:2+(hasFeature("memes")?1:0)+(hasFeature("soundboard")?1:0)
    onAboutToShow:{if(backend.releaseBuild)tabs.currentIndex=0}
    onOpened:{if(!backend.jokerMode){close();return;}backend.pranks.refresh();backend.joker.refresh();if(tabs.currentIndex===2)backend.soundboard.refresh()}
    onClosed:{gags.closePreview();removeSound.close();backend.soundboard.stop();backend.jokerSound.stop()}
    StingerDialog {id:removeSound;theme:root.theme;title:qsTr("Remove sound?");height:260;property var sound:({})
        contentItem:ColumnLayout {
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:removeSound.sound.label||"";textFormat:Text.PlainText}
            RowLayout {
                GlowButton {appearance:root.theme;reducedMotion:true;objectName:"confirmRemoveSound";text:qsTr("Remove");onClicked:{root.backend.soundboard.remove(removeSound.sound.id);removeSound.close()}}
                GlowButton {appearance:root.theme;reducedMotion:true;text:qsTr("Cancel");onClicked:removeSound.close()}
            }
        }
    }
    Connections {target:root.backend.soundboard;function onChanged(){if(!root.backend.soundboard.available)removeSound.close()}}
    contentItem:ColumnLayout {
        PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Local fun tools. Joker colors and sounds do not change your AI's personality or instructions.")}
        Flow {Layout.fillWidth:true;spacing:6
            Switch {objectName:"muteJokerLaugh";text:qsTr("Mute Joker laugh");checked:root.backend.jokerSound.muted;onToggled:root.backend.jokerSound.muted=checked}
            GlowButton {appearance:root.theme;reducedMotion:true;objectName:"previewJokerLaugh";text:qsTr("Preview laugh");enabled:!root.backend.jokerSound.muted&&root.backend.jokerSound.ready;onClicked:root.backend.jokerSound.play()}
            GlowButton {appearance:root.theme;reducedMotion:true;text:qsTr("Stop laugh");enabled:root.backend.jokerSound.playing;onClicked:root.backend.jokerSound.stop()}
        }
        PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;visible:root.backend.jokerSound.status.length>0;text:root.backend.jokerSound.status}
        TabBar {id:tabs;objectName:"prankTabs";Layout.fillWidth:true;Layout.minimumWidth:0;implicitWidth:0
            contentItem:ListView {model:tabs.contentModel;currentIndex:tabs.currentIndex;orientation:ListView.Horizontal;interactive:false;clip:true}
            TabButton {width:visible?tabs.width/root.tabCount:0;text:qsTr("Gag pages")}
            TabButton {visible:root.hasFeature("memes");enabled:visible;width:visible?tabs.width/root.tabCount:0;text:qsTr("Meme studio")}
            TabButton {width:visible?tabs.width/root.tabCount:0;objectName:"soundboardTab";visible:root.hasFeature("soundboard");enabled:visible;text:qsTr("Soundboard");onClicked:root.backend.soundboard.refresh()}
            TabButton {width:visible?tabs.width/root.tabCount:0;objectName:"jokerShortcutsTab";text:qsTr("Shortcuts")}
        }
        GagEditor {id:gags;visible:tabs.currentIndex===0;Layout.fillWidth:true;Layout.fillHeight:true;library:root.backend.pranks;joker:root.backend.joker;theme:root.theme}
        ColumnLayout {visible:tabs.currentIndex===1;Layout.fillWidth:true;Layout.fillHeight:true
            PlainLabel {Layout.fillWidth:true;text:qsTr("Meme & parody studio");font.pixelSize:26;font.bold:true;wrapMode:Text.Wrap}
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Create absurd posters, fictional ads and meme pictures. The Studio saves results in your public chat and gallery.")}
            GlowButton {appearance:root.theme;reducedMotion:true;objectName:"jokerMemeStudio";text:qsTr("Open meme maker");enabled:root.backend.app.available&&!root.backend.app.working&&!root.backend.busy;onClicked:{root.close();root.studioRequested("meme")}}
            GlowButton {appearance:root.theme;reducedMotion:true;text:qsTr("Generate a parody picture");visible:root.hasFeature("media");enabled:root.backend.app.available&&!root.backend.app.working&&!root.backend.busy;onClicked:{root.close();root.studioRequested("picture")}}
            Item {Layout.fillHeight:true}
        }
        ColumnLayout {visible:tabs.currentIndex===2;Layout.fillWidth:true;Layout.fillHeight:true
            PlainLabel {Layout.fillWidth:true;text:qsTr("Soundboard");font.pixelSize:26;font.bold:true;wrapMode:Text.Wrap}
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Make a short character line or silly announcement. Audio plays only when you choose to play it.")}
            GlowButton {appearance:root.theme;reducedMotion:true;objectName:"jokerVoiceStudio";text:qsTr("Create a sound");enabled:root.backend.app.available&&!root.backend.app.working&&!root.backend.busy;onClicked:{root.close();root.studioRequested("sound")}}
            RowLayout {
                GlowButton {appearance:root.theme;reducedMotion:true;objectName:"refreshSounds";text:qsTr("Refresh sounds");enabled:root.backend.soundboard.available&&!root.backend.soundboard.working;onClicked:root.backend.soundboard.refresh()}
                GlowButton {appearance:root.theme;reducedMotion:true;objectName:"stopSound";text:qsTr("Stop");onClicked:root.backend.soundboard.stop()}
                GlowButton {appearance:root.theme;reducedMotion:true;objectName:"exportSound";text:qsTr("Export WAV…");enabled:root.backend.soundboard.ready&&!root.backend.soundboard.working;onClicked:root.backend.soundboard.exportSound()}
            }
            ListView {id:sounds;objectName:"soundLibrary";Layout.fillWidth:true;Layout.fillHeight:true;clip:true;spacing:8;model:root.backend.soundboard.sounds
                ScrollBar.vertical:ScrollBar {}
                delegate:RowLayout {
                    required property var modelData
                    width:sounds.width
                    ColumnLayout {Layout.fillWidth:true;Layout.minimumWidth:0
                        PlainLabel {Layout.fillWidth:true;text:modelData.label;textFormat:Text.PlainText;elide:Text.ElideRight;font.bold:true}
                        PlainLabel {Layout.fillWidth:true;text:modelData.voice+" · "+modelData.seconds+qsTr(" sec");textFormat:Text.PlainText;elide:Text.ElideRight}
                    }
                    GlowButton {appearance:root.theme;reducedMotion:true;objectName:"playSavedSound";text:root.backend.soundboard.current===modelData.id&&root.backend.soundboard.playing?qsTr("Playing"):qsTr("Play");onClicked:root.backend.soundboard.playSound(modelData.id)}
                    GlowButton {appearance:root.theme;reducedMotion:true;text:qsTr("Remove…");onClicked:{removeSound.sound=modelData;removeSound.open()}}
                }
            }
            PlainLabel {objectName:"soundStatus";Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.backend.soundboard.status;textFormat:Text.PlainText}
        }
        ColumnLayout {visible:tabs.currentIndex===3;Layout.fillWidth:true;Layout.fillHeight:true
        PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Your own shortcuts: a VPN dashboard, a local tool, a maker project, anything with a web address. Saved only on this PC. Opening a link does not enable a VPN.")}
        ScrollView {id:scroll;Layout.fillWidth:true;Layout.fillHeight:true;clip:true;contentWidth:availableWidth
            ColumnLayout {width:scroll.availableWidth;spacing:18
                Repeater {model:root.backend.jokerLinks;delegate:ColumnLayout {
                    required property var modelData
                    required property int index
                    Layout.fillWidth:true
                    TextField {id:label;objectName:"shortcutName"+index;Layout.fillWidth:true;text:modelData.label;maximumLength:60;placeholderText:qsTr("Shortcut name")}
                    TextField {id:url;objectName:"shortcutUrl"+index;Layout.fillWidth:true;text:modelData.url;maximumLength:2048;placeholderText:qsTr("https://… or http://localhost:…")}
                    RowLayout {
                        GlowButton {appearance:root.theme;reducedMotion:true;objectName:"saveShortcut"+index;text:qsTr("Save");onClicked:root.message=root.backend.saveJokerLink(index,label.text,url.text)?qsTr("Shortcut saved on this PC."):qsTr("Use a name and a complete HTTP or HTTPS address without a password.")}
                        GlowButton {appearance:root.theme;reducedMotion:true;objectName:"openShortcut"+index;text:qsTr("Open saved link");enabled:modelData.url.length>0;onClicked:root.backend.openJokerLink(index)}
                        GlowButton {appearance:root.theme;reducedMotion:true;objectName:"clearShortcut"+index;text:qsTr("Clear");enabled:modelData.url.length>0;onClicked:root.backend.saveJokerLink(index,"","")}
                    }
                }}
            }
        }
        }
        PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.message||root.backend.joker.status;textFormat:Text.PlainText}
        GlowButton {appearance:root.theme;reducedMotion:true;objectName:"closeJokerDeck";text:qsTr("Close");onClicked:root.close()}
    }
}
