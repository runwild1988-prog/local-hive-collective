import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtMultimedia

Item {
    id: win
    objectName:"stingerView"
    onVisibleChanged:{backend.setPublicSuppressed(!visible || privateDialog.visible);if(!visible){recoveredDialog.close();modelFoldersDialog.close();modelDialog.close();fixDialog.close();pictureDialog.close();videoDialog.close();newProjectDialog.close();capabilityDialog.close();appDialogs.closeAll();emojiPicker.close();chatMenu.close();jokerDeck.close()}}
    function hasFeature(name){return !backend.releaseBuild || backend.capabilities[name]===true}
    property var recoveredDrafts:[]
    property bool embedded:false
    required property var backend
    required property var privateController
    required property var theme
    StingerLook { id: look; base: win.theme; neon: backend.jokerMode }
    readonly property var appearance: look
    property bool glitch:false
    Timer { interval:18000+Math.random()*27000;repeat:true;running:win.visible && !privateDialog.visible && win.Window.active && look.neon && !backend.reducedMotion;onTriggered:{win.glitch=true;glitchEnd.restart();interval=18000+Math.random()*27000} }
    Timer {id:glitchEnd;interval:110;onTriggered:win.glitch=false}
    Rectangle {z:1000;visible:win.glitch && look.neon && !backend.reducedMotion && !privateDialog.visible;x:win.width*.16;y:win.height*.19;width:win.width*.42;height:2;color:look.accent;opacity:.45;Accessible.ignored:true}

    Rectangle { anchors.fill: parent; color: win.appearance.background }
    Rectangle { anchors.top: parent.top; width: parent.width; height: 2; visible: look.neon; gradient: Gradient { orientation: Gradient.Horizontal; GradientStop { position: 0; color: look.signal } GradientStop { position: 0.35; color: look.trim } GradientStop { position: 0.65; color: look.accent } GradientStop { position: 1; color: look.colors.yellow } } }
    signal closeRequested()
    readonly property var controls: backend.controls
    property string correctionBefore:""
    property string correctionAfter:""
    property bool skipAutoCorrection:false
    property int checkedCursor:0
    Timer {id:spellTimer;interval:450;onTriggered:{if(win.hasFeature("writing")&&win.publicReady&&composer.text.length<=8000){win.checkedCursor=composer.cursorPosition;backend.writing.check(composer.text)}}}
    Connections {target:backend.writing
        function onFixed(original,replacement){if(!win.visible||privateDialog.visible)return;fixDialog.original=original;fixDialog.replacement=replacement;fixDialog.open()}
        function onChecked(original,words){
            if(!win.visible||privateDialog.visible||composer.text!==original||composer.inputMethodComposing||!backend.writing.autoCorrect||win.skipAutoCorrection||composer.cursorPosition!==win.checkedCursor)return
            const before=original.slice(0,composer.cursorPosition),match=before.match(new RegExp("([a-z][a-z']{2,})[ .,!?;:]$"))
            if(!match||before.indexOf("`")>=0||before.indexOf("://")>=0||before.startsWith("/"))return
            const at=before.length-match[0].length,lines=original.slice(0,at).split("\n"),line=lines.length-1,column=lines[line].length
            for(let w of words)if(w.line===line&&w.at===column&&w.word===match[1]&&w.fix&&w.fix!==w.word){
                const cursor=composer.cursorPosition
                win.correctionBefore=original
                composer.remove(at,at+w.word.length);composer.insert(at,w.fix);composer.cursorPosition=cursor+w.fix.length-w.word.length
                win.correctionAfter=composer.text;return
            }
        }
    }
    readonly property bool chatModelDiffers:backend.savedChatModel.length>0&&backend.savedChatModel!==controls.currentModel
    readonly property bool wideChats:width>=1000
    readonly property bool canSwitchChat:publicReady && controls.files.length===0 && composer.text.length===0
    readonly property bool publicReady: backend.jokerSync.ready && backend.connected && !backend.busy && !backend.uncertain && !backend.chatControlPending && backend.sessionAction.length===0 && !controls.working && !backend.writing.busy && !backend.app.working && !controls.recording && !privateDialog.visible
    readonly property bool hasDraft: recoveredDrafts.length>0 || controls.files.length>0 || composer.text.length>0 || taskInstruction.text.length>0 || jobDialogs.hasDraft || appDialogs.hasDraft || runtimeSetup.instructionDirty
    function renameSavedChat(chatId, title) {
        if (!publicReady) return
        renameDialog.chatId=chatId; renameTitle.text=title; renameDialog.open()
    }
    function deleteSavedChat(chatId, title) {
        if (!canSwitchChat) return
        deleteDialog.chatId=chatId; deleteDialog.chatTitle=title; deleteDialog.open()
    }
    function chatContext(entry, x, y) {
        if (!canSwitchChat) return
        // Capture the target before opening: list updates may recycle delegates.
        sidebarMenu.chatId=entry.modelData.id; sidebarMenu.chatTitle=entry.modelData.title
        sidebarMenu.popup(entry, x, y)
    }
    function clearDrafts() { recoveredDrafts=[];composer.clear(); taskInstruction.clear(); jobDialogs.clearDrafts(); controls.clearFiles();appDialogs.clearDrafts();runtimeSetup.clearDrafts() }
    Material.theme: win.appearance.light ? Material.Light : Material.Dark
    Material.accent: win.appearance.accent
    Material.background: win.appearance.background
    Material.foreground: win.appearance.foreground
    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    function taskState(state) {
        return ({queued:qsTr("Waiting"),running:qsTr("Working"),blocked:qsTr("Needs you"),uncertain:qsTr("Interrupted — check result"),stop_requested:qsTr("Stopping"),cancelled:qsTr("Stopped"),failed:qsTr("Failed"),completed:qsTr("Assistant reports complete")})[state] || state
    }
    function replyHtml(html) {
        // Rich text is already produced by the inert C++ renderer. Only the
        // trusted presentation color changes; links keep their confirmation.
        return look.neon ? html.replace("</head>", "<style>a { color: " + look.accent + "; }</style></head>") : html
    }
    function sendMessage() { if (!win.visible || privateDialog.visible) return; const draft=composer.text; composer.clear(); if (backend.send(draft)) {conversation.following=true;conversation.settlePosition()} else if(composer.text.length===0) composer.text=draft }
    Shortcut { enabled:win.visible && !privateDialog.visible; sequence: "Ctrl+Return"; onActivated: win.sendMessage() }
    Shortcut { enabled:win.visible && !privateDialog.visible && !win.embedded; sequence: "Ctrl+Q"; onActivated: win.closeRequested() }
    Shortcut { enabled:win.visible && !privateDialog.visible && controls.modelsAvailable; sequence: "Ctrl+M"; onActivated:{modelDialog.preferSaved=false;modelDialog.open();if(win.publicReady)controls.refreshModels()} }
    Shortcut { enabled:win.hasFeature("tasks") && win.visible && !privateDialog.visible; sequence: "Ctrl+T"; onActivated: { tasksDrawer.open(); backend.refreshTasks() } }
    Shortcut { enabled:win.hasFeature("private") && win.visible && !privateDialog.visible && privateController.enabled; sequence: "Ctrl+P"; onActivated: { if(!controls.working && !backend.app.working && !controls.recording) privateDialog.open() } }
    Shortcut { enabled:win.visible && !privateDialog.visible && !win.embedded; sequence: "F1"; onActivated: help.open() }
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true
        RowLayout {
            anchors.fill:parent;anchors.margins:win.height<650?8:16;spacing:20
            Rectangle {
                id:sidebar;objectName:"chatSidebar";visible:win.wideChats;Layout.preferredWidth:260;Layout.fillHeight:true;Layout.topMargin:6;Layout.bottomMargin:6
                color:win.appearance.colors.lighter_background || win.appearance.background;radius:42
                border.color:Qt.rgba(look.accent.r,look.accent.g,look.accent.b,.22)
                Rectangle {anchors.fill:parent;anchors.topMargin:6;anchors.leftMargin:3;anchors.rightMargin:-3;anchors.bottomMargin:-6;radius:42;color:look.light?"#14000000":"#70000000";z:-1}
                NeonComb { x:20; y:20+sidebarList.y+sidebarList.height-height; width:sidebarList.width; height: Math.min(200, Math.max(0, sidebarList.height-sidebarList.contentHeight-24)); visible:look.neon; ink:look.accent; lights:[look.signal,look.accent,look.colors.yellow,look.trim]; corner:Qt.BottomLeftCorner; strength:look.light?0.45:0.85 }
                ColumnLayout {
                    anchors.fill:parent;anchors.margins:20;spacing:10
                    RowLayout {Layout.fillWidth:true;spacing:10
                        Image {objectName:"stingerBadge";source:"qrc:/stinger/stinger.png";Layout.preferredWidth:44;Layout.preferredHeight:44;fillMode:Image.PreserveAspectFit;sourceSize.width:88;sourceSize.height:88;Accessible.ignored:true}
                        PlainLabel {text:qsTr("Chats");font.bold:true;font.pixelSize:18;color:win.appearance.foreground}
                    }
                    GlowButton {appearance:look;reducedMotion:backend.reducedMotion;objectName:"sidebarNewChat";Layout.fillWidth:true;text:qsTr("New chat");enabled:win.canSwitchChat;onClicked:win.backend.newChat()}
                    ListView {
                        id:sidebarList;objectName:"chatSidebarList";Layout.fillWidth:true;Layout.fillHeight:true;clip:true;spacing:4;model:win.backend.chatModel
                        ScrollBar.vertical:ScrollBar {}
                        delegate:ItemDelegate {
                            id:chatEntry;objectName:"chatEntry_"+modelData.id
                            required property var entry
                            readonly property var modelData:entry
                            width:ListView.view.width;highlighted:modelData.id===win.backend.currentChat;enabled:win.canSwitchChat
                            leftPadding:look.neon?24:12
                            Rectangle {visible:look.neon && chatEntry.highlighted;anchors.left:parent.left;anchors.top:parent.top;anchors.bottom:parent.bottom;width:3;color:look.signal}
                            Rectangle {visible:look.neon;anchors.left:parent.left;anchors.leftMargin:11;anchors.verticalCenter:parent.verticalCenter;width:6;height:6;rotation:45;color:chatEntry.highlighted?look.signal:look.accent}
                            contentItem:PlainLabel {text:chatEntry.modelData.title;textFormat:Text.PlainText;elide:Text.ElideRight;verticalAlignment:Text.AlignVCenter;color:win.appearance.foreground}
                            onClicked:win.backend.openChat(modelData.id)
                            TapHandler {
                                acceptedButtons:Qt.RightButton
                                onTapped:(point)=>win.chatContext(chatEntry,point.position.x,point.position.y)
                            }
                            Keys.onPressed:(event)=>{
                                if(event.key===Qt.Key_Menu || (event.key===Qt.Key_F10 && event.modifiers===Qt.ShiftModifier)) {
                                    win.chatContext(chatEntry,0,chatEntry.height);event.accepted=true
                                }
                            }
                            Accessible.name:modelData.title
                        }
                    }
                    Item {id:sidebarFooter;Layout.fillWidth:true;Layout.preferredHeight:win.wideChats?navigation.implicitHeight:0}
                }
            }
            ColumnLayout {
            id:chatColumn;Layout.fillWidth:true;Layout.fillHeight:true;spacing:6
            ColumnLayout {objectName:"firstRunSetup";Layout.fillWidth:true;visible:backend.releaseBuild&&backend.connected&&!controls.currentModel.length
                PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Choose a model to begin. Link a model folder or connect to a running model server.");color:win.appearance.foreground}
                Flow {Layout.fillWidth:true;spacing:8
                    ChipButton {appearance:win.appearance;text:qsTr("Choose model folder…");enabled:win.publicReady;onClicked:modelFoldersDialog.open()}
                    ChipButton {appearance:win.appearance;text:qsTr("Connect to a running model…");enabled:win.publicReady;onClicked:runtimeSetup.showSection("connection")}
                }
            }
            GridLayout {
                id:chatHeader;objectName:"chatHeader";Layout.fillWidth:true;columns:win.wideChats?4:(win.width>=812?6:4);columnSpacing:8;rowSpacing:2
                RowLayout {
                    Layout.minimumWidth:0;Layout.maximumWidth:win.width<700?130:260
                    spacing:4
                    JokerHex {objectName:"headerJoker";visible:look.neon;Layout.preferredWidth:36;Layout.preferredHeight:36;comb:look.signal;comb2:look.accent;grin:look.trim;eyes:look.colors.yellow;fill:look.background;glow:look.light?0:.6}
                    ColumnLayout {Layout.fillWidth:true;Layout.minimumWidth:0;spacing:0
                    PlainLabel {
                        id:titleLabel;objectName:"assistantTitle";Layout.fillWidth:true;Layout.minimumWidth:0;elide:Text.ElideRight;text:backend.catalog.assistantName;font.pixelSize:22;font.bold:true;font.letterSpacing:look.neon?1:0;color:look.neon?look.signal:look.foreground
                        PlainText {visible:look.neon&&!look.light;x:-1.5;y:1;z:-1;width:titleLabel.width;elide:Text.ElideRight;text:titleLabel.text;font:titleLabel.font;color:look.trim;Accessible.ignored:true}
                        PlainText {visible:look.neon&&!look.light;x:1.5;y:-1;z:-1;width:titleLabel.width;elide:Text.ElideRight;text:titleLabel.text;font:titleLabel.font;color:"#52cbd6";Accessible.ignored:true}
                        ToolTip.visible:headerHover.hovered;ToolTip.text:qsTr("Your assistant · Connected workspace");HoverHandler{id:headerHover}
                    }
                    PlainLabel {objectName:"interfaceSubtitle";text:qsTr("Stinger Interface");font.pixelSize:10;opacity:.55}
                    }
                }
                PlainComboBox {id:history;visible:!win.wideChats;Layout.preferredHeight:40;Layout.fillWidth:true;Layout.minimumWidth:120;Layout.maximumWidth:320;model:win.backend.chats;textRole:"title";valueRole:"id";enabled:win.publicReady && win.controls.files.length===0 && composer.text.length===0;displayText:currentIndex<0?qsTr("Past chats"):currentText;onActivated:win.backend.openChat(currentValue)}
                PlainLabel {objectName:"status";visible:!backend.releaseBuild;Layout.fillWidth:true;Layout.minimumWidth:90;text:win.backend.status;textFormat:Text.PlainText;elide:Text.ElideRight;color:win.backend.connected?win.appearance.foreground:win.appearance.colors.red;PlainToolTip {visible:statusHover.hovered;text:win.backend.status}HoverHandler{id:statusHover}}
                ChipButton {appearance:win.appearance;Layout.preferredHeight:40;objectName:"reconnect";visible:!win.backend.connected;text:qsTr("Reconnect");onClicked:win.backend.reconnect();Material.roundedScale:win.appearance.radius}
                ToolButton {objectName:"activityToggle";font.pixelSize:11;Layout.preferredHeight:28;text:activityPanel.visible?qsTr("Hide activity"):qsTr("Activity");checkable:true;checked:activityPanel.expanded;onClicked:activityPanel.expanded=!activityPanel.expanded}
            }
            PlainLabel {objectName:"connectionStatus";visible:backend.releaseBuild;Layout.fillWidth:true;Layout.minimumWidth:0;text:backend.status;textFormat:Text.PlainText;wrapMode:Text.Wrap;color:backend.connected?win.appearance.foreground:win.appearance.colors.red}
            PlainLabel {objectName:"compactionNotice";Layout.fillWidth:true;visible:text.length>0;text:backend.compactionNotice;textFormat:Text.PlainText;wrapMode:Text.Wrap;color:look.colors.muted}
                ColumnLayout {
                    id:activityPanel;property bool expanded:false;visible:expanded;Layout.fillWidth:true
                    property double now:Date.now()
                    Timer {interval:1000;repeat:true;running:activityPanel.visible&&backend.busy;onTriggered:activityPanel.now=Date.now()}
                    PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;color:look.colors.muted;text:backend.busy?(backend.activityUpdated>0?qsTr("Working · last update %1 seconds ago").arg(Math.max(0,Math.floor((activityPanel.now-backend.activityUpdated)/1000))):qsTr("Working · waiting for an update")):qsTr("Recent activity");textFormat:Text.PlainText}
                    ScrollView {Layout.fillWidth:true;Layout.preferredHeight:Math.min(140,Math.max(48,activityText.contentHeight+12));clip:true
                        TextArea {id:activityText;objectName:"activityText";text:backend.activity.length?backend.activity:qsTr("Tool steps and model monologue appear here when available. Enable Think longer in Chat options for supported models.");readOnly:true;selectByMouse:true;wrapMode:TextEdit.Wrap;textFormat:TextEdit.PlainText;color:look.foreground;font.family:"JetBrains Mono";font.pixelSize:12;background:Rectangle {color:look.colors.lighter_background}}
                    }
                }
            PlainLabel {visible:backend.project.length>0;Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Project: %1").arg(backend.project);textFormat:Text.PlainText}
            RowLayout {visible:backend.gpuWait.length>0
                PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Waiting for the graphics card: %1").arg(backend.gpuWait);textFormat:Text.PlainText}
                ChipButton {appearance:win.appearance;objectName:"gpuRunAnyway";text:qsTr("Run anyway…");onClicked:gpuDialog.open()}
            }
            PlainLabel { visible: backend.uncertain; Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("Connection interrupted during work. Check the interrupted chat before starting another task. Nothing was resent."); color: win.appearance.colors.yellow || win.appearance.accent }
            Flow {visible:backend.uncertain;Layout.fillWidth:true;spacing:6
                ChipButton {appearance:win.appearance;objectName:"openAssistant";visible:!backend.releaseBuild;text:qsTr("Open connected service");enabled:backend.browserUrl.length>0;onClicked:Qt.openUrlExternally(backend.browserUrl)}
                ChipButton {appearance:win.appearance;text:qsTr("Reviewed; start new chat");enabled:backend.connected && !backend.busy;onClicked:backend.reviewedUncertain()}
                ChipButton {appearance:win.appearance;objectName:"keepInterruptedChat";text:qsTr("Keep going in this chat");enabled:backend.canKeepChat;onClicked:backend.keepInterruptedChat()}
            }
            Rectangle {
                Layout.fillWidth: true; Layout.fillHeight: true
                color:"transparent"
                NeonComb {anchors.right:parent.right;anchors.top:parent.top;width:Math.min(300,parent.width*.45);height:Math.min(210,parent.height*.4);visible:look.neon && conversation.count===0 && backend.liveReply.length===0;ink:look.accent;lights:[look.signal,look.accent,look.colors.yellow,look.trim];strength:look.light?.4:.85}
                ListView {
                    id: conversation; objectName: "conversation"
                    anchors.top:parent.top;anchors.bottom:parent.bottom;anchors.horizontalCenter:parent.horizontalCenter
                    anchors.topMargin:12
                    width:Math.min(parent.width-8,800)
                    spacing:28; clip: true; model: backend.messageModel
                    property bool following:true
                    property real readingY:0
                    property string readingKey:""
                    property real readingOffset:0
                    function rememberPosition(){
                        following=atYEnd;readingY=Math.max(originY,Math.min(contentY,originY+Math.max(0,contentHeight-height)))
                        for(let y=2;y<height;y+=6){
                            const i=indexAt(20,contentY+y),row=i>=0?itemAtIndex(i):null
                            if(row){readingKey=row.modelData.rowKey;readingOffset=row.y-readingY;return}
                        }
                        readingKey=""
                    }
                    function settlePosition(){Qt.callLater(function(){
                        if(conversation.following)conversation.positionViewAtEnd()
                        else {
                            const i=win.backend.messageModel.indexOfKey(conversation.readingKey)
                            if(i>=0){
                                if(!conversation.itemAtIndex(i))conversation.positionViewAtIndex(i,ListView.Beginning)
                                const row=conversation.itemAtIndex(i)
                                if(row)conversation.contentY=Math.max(conversation.originY,Math.min(row.y-conversation.readingOffset,conversation.originY+Math.max(0,conversation.contentHeight-conversation.height)))
                            }else conversation.contentY=Math.max(conversation.originY,Math.min(conversation.readingY,conversation.originY+Math.max(0,conversation.contentHeight-conversation.height)))
                        }
                    })}
                    ScrollBar.vertical: ScrollBar {id:chatScroll;onPressedChanged:{if(pressed)conversation.following=false;else conversation.rememberPosition()}}
                    WheelHandler {target:null;blocking:false;onWheel:function(event){conversation.following=false;event.accepted=false;Qt.callLater(conversation.rememberPosition)}}
                    onMovementStarted:following=false
                    onMovementEnded:rememberPosition()
                    onContentYChanged:if(moving || chatScroll.pressed)rememberPosition()
                    onCountChanged:settlePosition()
                    onContentHeightChanged:settlePosition()
                    onHeightChanged:settlePosition()
                    footer:Column {
                        objectName:"liveReplyRow";width:conversation.width-16;spacing:6;visible:win.backend.liveReply.length>0;height:visible?implicitHeight:0
                        PlainLabel {text:qsTr("Your assistant is writing…");font.bold:true;color:win.appearance.accent}
                        TextEdit {objectName:"liveReplyText";width:parent.width;text:win.backend.liveReply;readOnly:true;selectByMouse:true;wrapMode:TextEdit.Wrap;textFormat:TextEdit.PlainText;color:win.appearance.foreground;font.pixelSize:16}
                    }
                    delegate: Item {
                        id:messageRow
                        required property var entry
                        readonly property var modelData:entry
                        readonly property bool isSummary:modelData.kind==="summary"
                        readonly property bool isUser:!isSummary&&modelData.role===qsTr("You")
                        width:ListView.view.width-16;height:messageContent.height+(isUser?24:8)
                        Rectangle {objectName:"userBubble";visible:messageRow.isUser;x:messageContent.x-12;y:0;width:messageContent.width+24;height:parent.height;radius:18;color:win.appearance.colors.lighter_background || win.appearance.background;border.color:win.appearance.colors.selection}
                        Column {
                        id:messageContent;readonly property var modelData:messageRow.modelData
                        x:messageRow.isUser?parent.width-width-12:0;y:messageRow.isUser?12:0
                        width:messageRow.isUser?Math.min(parent.width*.8-24,Math.max(24,userTextSize.implicitWidth+2)):parent.width;spacing:6
                        PlainText {id:userTextSize;visible:false;text:messageRow.isUser?messageContent.modelData.body:"";textFormat:Text.PlainText;font.pixelSize:16;wrapMode:Text.NoWrap}
                        function ensurePicture(){if(visible && modelData.kind==="image" && modelData.imageState==="new")backend.requestPicture(modelData.imageKey)}
                        Component.onCompleted:ensurePicture()
                        onVisibleChanged:ensurePicture()
                        PlainLabel {objectName:messageRow.isSummary?"summaryHeading":"";width:parent.width;wrapMode:Text.Wrap;visible:!messageRow.isUser;text:messageRow.isSummary?qsTr("Earlier part of this chat, summarized"):(parent.modelData.role===qsTr("Assistant")?backend.catalog.assistantName:parent.modelData.role);font.bold:!messageRow.isSummary;color:messageRow.isSummary?win.appearance.foreground:win.appearance.accent;opacity:messageRow.isSummary?0.75:1;textFormat:Text.PlainText}
                        ChipButton {appearance:win.appearance;objectName:parent.modelData.kind==="video"?"openVideo":"";visible:parent.modelData.kind==="video";text:qsTr("Open video");onClicked:{videoDialog.open();backend.video.open(parent.modelData.videoPath)}}
                        Row {visible:backend.jokerMode&&parent.modelData.kind==="sound";spacing:8
                            ChipButton {appearance:win.appearance;objectName:parent.parent.modelData.kind==="sound"?"playChatSound":"";text:qsTr("Play sound");onClicked:backend.soundboard.playSound(parent.parent.modelData.prankId)}
                            ChipButton {appearance:win.appearance;text:qsTr("Stop");onClicked:backend.soundboard.stop()}
                        }
                        ChipButton {appearance:win.appearance;objectName:parent.modelData.kind==="gag"?"openChatGag":"";visible:backend.jokerMode&&parent.modelData.kind==="gag";text:qsTr("Open gag page");onClicked:backend.joker.openPage(parent.modelData.prankId)}
                        ChipButton {appearance:win.appearance;objectName:parent.modelData.kind==="artifact"?"openArtifact":"";visible:parent.modelData.kind==="artifact";text:qsTr("Open document in browser");onClicked:backend.openArtifact(parent.modelData.rowKey)}
                        Image {
                            id:picture;objectName:parent.modelData.kind==="image"?"conversationPicture":"";visible:parent.modelData.kind==="image"
                            width:Math.min(parent.width,800);height:visible?Math.min(420,Math.max(120,conversation.height-140)):0
                            horizontalAlignment:Image.AlignLeft;source:parent.modelData.imageSource || "";fillMode:Image.PreserveAspectFit;asynchronous:true;cache:false
                            Accessible.name:parent.modelData.imageCaption || ""
                            TapHandler {enabled:picture.status===Image.Ready;onTapped:{pictureDialog.pictureSource=picture.source;pictureDialog.open()}}
                        }
                        ChipButton {appearance:win.appearance;objectName:parent.modelData.kind==="image"?"enlargePicture":"";visible:parent.modelData.kind==="image" && parent.modelData.imageState==="loaded";text:qsTr("Enlarge picture");onClicked:{pictureDialog.pictureSource=picture.source;pictureDialog.open()}}
                        ChipButton {appearance:win.appearance;objectName:parent.modelData.kind==="image"?"copyPicture":"";visible:parent.modelData.kind==="image" && parent.modelData.imageState==="loaded";text:qsTr("Copy picture");onClicked:backend.copyPicture(String(picture.source))}
                        PlainLabel {width:parent.width;visible:parent.modelData.kind==="image";text:parent.modelData.imageCaption || "";textFormat:Text.PlainText;wrapMode:Text.Wrap;opacity:.7}
                        PlainLabel {width:parent.width;visible:parent.modelData.kind==="image" && parent.modelData.imageState!=="loaded";text:parent.modelData.imageState==="loading"?qsTr("Loading picture…"):parent.modelData.imageError || qsTr("Picture not loaded");textFormat:Text.PlainText;wrapMode:Text.Wrap}
                        ChipButton {appearance:win.appearance;visible:parent.modelData.kind==="image" && ["new","failed","evicted"].indexOf(parent.modelData.imageState)>=0;text:qsTr("Load picture");onClicked:backend.loadPicture(parent.modelData.imageKey)}
                        TextEdit { objectName:"replyBody"; width:parent.width; text:parent.modelData.richBody?win.replyHtml(parent.modelData.richBody):parent.modelData.body; readOnly:true;selectByMouse:true;wrapMode:TextEdit.Wrap;textFormat:parent.modelData.richBody?TextEdit.RichText:TextEdit.PlainText;color:win.appearance.foreground;font.pixelSize:16;onLinkActivated:function(link){win.backend.previewLink(parent.modelData.rowKey,link)}
                            onSelectedTextChanged:{if(win.backend && parent && parent.modelData)win.backend.protectReplySelection(parent.modelData.rowKey,selectedText.length>0)}
                            Component.onDestruction:{if(win.backend && parent && parent.modelData)win.backend.protectReplySelection(parent.modelData.rowKey,false)}
                        }
                        ToolButton {
                            objectName:"readAloud";visible:win.hasFeature("read_aloud") && parent.modelData.role===qsTr("Assistant") && parent.modelData.kind!=="image" && parent.modelData.kind!=="video" && parent.modelData.kind!=="sound" && parent.modelData.kind!=="gag"
                            implicitWidth:32;implicitHeight:32;icon.source:"qrc:/stinger/speaker.svg";icon.width:18;icon.height:18;icon.color:win.appearance.foreground
                            display:AbstractButton.IconOnly;text:qsTr("Read aloud");Accessible.name:text;ToolTip.text:text;ToolTip.visible:hovered || activeFocus
                            enabled:win.publicReady;onClicked:win.controls.speak(parent.modelData.body)
                        }
                    }
                    }
                }
                Column {
                    anchors.centerIn: parent; width: parent.width - 60; spacing: 12
                    visible: conversation.count === 0 && win.backend.liveReply.length === 0
                    JokerHex { anchors.horizontalCenter:parent.horizontalCenter; width:Math.min(240,Math.max(80,parent.parent.height-130));height:width;visible:look.neon;comb:look.signal;comb2:look.accent;grin:look.trim;eyes:look.colors.yellow;fill:look.background;glow:look.light?0:0.65 }
                    PlainLabel {visible:look.neon;width:parent.width;horizontalAlignment:Text.AlignHCenter;wrapMode:Text.Wrap;font.pixelSize:win.width<700?18:23;font.bold:true;color:look.foreground;text:qsTr("Let’s put a grin on that to-do list.")}
                    PlainLabel { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; color:look.neon?look.colors.muted:look.foreground; opacity:look.neon?1:0.6; text: look.neon?qsTr("Ask, plan, build, or make something... HA HA HA."):qsTr("What would you like your assistant to do?\nTool activity and replies will appear here.") }
                }
            }
            Frame {
                visible: backend.approval.length > 0
                Layout.fillWidth: true
                ColumnLayout {
                    anchors.fill: parent
                    PlainLabel { text: qsTr("Your approval is needed"); font.bold: true }
                    ScrollView {
                        id:approvalScroll;objectName:"approvalScroll";Layout.fillWidth:true
                        readonly property bool overflowing:contentHeight>availableHeight+1
                        ScrollBar.vertical.objectName:"approvalBar"
                        ScrollBar.vertical.policy:approvalScroll.overflowing?ScrollBar.AlwaysOn:ScrollBar.AlwaysOff
                        ScrollBar.horizontal.policy:ScrollBar.AlwaysOff
                        Layout.preferredHeight:Math.min(approvalText.implicitHeight,Math.max(64,win.height*0.22))
                        Layout.maximumHeight:Math.max(64,win.height*0.22)
                        contentWidth:availableWidth;clip:true
                        TextArea {
                            id:approvalText;objectName:"approvalText";text:backend.approval
                            textFormat:TextEdit.PlainText;wrapMode:TextEdit.Wrap;readOnly:true;selectByMouse:true
                            color:win.appearance.foreground
                        }
                    }
                    PlainLabel {
                        objectName:"approvalOverflowNote";visible:approvalScroll.overflowing
                        Layout.fillWidth:true;wrapMode:Text.Wrap;color:win.appearance.foreground
                        text:qsTr("Lines: %1. Scroll to read everything before allowing.").arg(backend.approval.replace(/\r\n/g,"\n").replace(/\n$/,"").split("\n").length)
                    }
                    RowLayout {
                        ChipButton {appearance:win.appearance; objectName: "approve"; text: qsTr("Allow this action"); onClicked: backend.approve(true); Material.roundedScale: win.appearance.radius }
                        ChipButton {appearance:win.appearance; objectName: "deny"; text: qsTr("Decline"); onClicked: backend.approve(false); Material.roundedScale: win.appearance.radius }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth:true; visible:controls.files.length>0
                PlainLabel {text:qsTr("Public attachments")}
                PlainComboBox {id:attachments;Layout.fillWidth:true;model:controls.files;textRole:"name"}
                ChipButton {appearance:win.appearance;text:qsTr("Remove");enabled:attachments.currentIndex>=0;onClicked:controls.removeFile(attachments.currentIndex)}
            }
            RowLayout {visible:win.chatModelDiffers;Layout.fillWidth:true
                PlainLabel {Layout.fillWidth:true;elide:Text.ElideRight;text:qsTr("Last used in this chat: %1").arg(backend.savedChatModel);textFormat:Text.PlainText;font.pixelSize:11}
                ToolButton {objectName:"restoreChatModel";text:qsTr("Choose chat model…");enabled:win.publicReady;onClicked:{modelDialog.preferSaved=true;modelDialog.open();controls.refreshModels()}}
            }
            ChipButton {appearance:win.appearance;objectName:"recoveredDraftsButton";visible:win.recoveredDrafts.length>0;text:qsTr("Unsent messages (%1)").arg(win.recoveredDrafts.length);onClicked:recoveredDialog.open()}
            PlainLabel { Layout.fillWidth:true; text:controls.status; textFormat:Text.PlainText; wrapMode:Text.Wrap; visible:text.length>0; opacity:.8 }
            Frame {
                objectName:"composerFrame";Layout.fillWidth:true;Layout.maximumWidth:820;Layout.alignment:Qt.AlignHCenter;padding:8
                background:Rectangle {color:win.appearance.colors.lighter_background || win.appearance.background;border.color:look.neon && composer.activeFocus?look.signal:win.appearance.colors.selection;radius:20}
                contentItem:ColumnLayout {
                    spacing:0
                    ScrollView {
                        objectName:"composerScroll";Layout.fillWidth:true;Layout.preferredHeight:Math.min(160,Math.max(44,composer.contentHeight+composer.topPadding+composer.bottomPadding))
                        TextArea {id:composer;objectName:"composer";placeholderText:length===0 && preeditText.length===0?(backend.releaseBuild?qsTr("Write a message…"):qsTr("Message %1…").arg(backend.catalog.assistantName)):"";wrapMode:TextEdit.Wrap;selectByMouse:true;textFormat:TextEdit.PlainText;background:Item {}
                            Keys.onPressed:function(event){if(event.matches(StandardKey.Undo))win.skipAutoCorrection=true;else if(event.text.length)win.skipAutoCorrection=false;if(event.matches(StandardKey.Paste) && win.hasFeature("attachments") && win.publicReady && controls.pastePicture())event.accepted=true}
                            Component.onCompleted:backend.writing.setDocument(textDocument)
                            property string spellSnapshot:""
                            onTextChanged:{if(text!==spellSnapshot){spellSnapshot=text;backend.writing.clearMarks();if(!inputMethodComposing)spellTimer.restart()}}
                            TapHandler {acceptedButtons:Qt.RightButton;onTapped:composerMenu.popup()}
                            Menu {id:composerMenu
                                MenuItem {text:qsTr("Cut");enabled:composer.selectedText.length>0;onTriggered:composer.cut()}
                                MenuItem {text:qsTr("Copy");enabled:composer.selectedText.length>0;onTriggered:composer.copy()}
                                MenuItem {objectName:"pasteComposer";text:qsTr("Paste");enabled:win.publicReady;onTriggered:{if(!win.hasFeature("attachments") || !controls.pastePicture())composer.paste()}}
                                MenuItem {text:qsTr("Select all");onTriggered:composer.selectAll()}
                            }
                            // The Material label otherwise floats over this borderless composer.
                            topPadding:12;bottomPadding:12;placeholderTextColor:look.neon?look.colors.muted:Qt.rgba(look.foreground.r,look.foreground.g,look.foreground.b,0.6)
                            Keys.onReturnPressed:function(event){if(event.modifiers & Qt.ShiftModifier || inputMethodComposing){event.accepted=false;return;}win.sendMessage();event.accepted=true}
                            Keys.onEnterPressed:function(event){if(event.modifiers & Qt.ShiftModifier || inputMethodComposing){event.accepted=false;return;}win.sendMessage();event.accepted=true}
                        }
                    }
                    RowLayout {Layout.fillWidth:true;visible:composer.text.trim().length>0
                        ToolButton {objectName:"fixMessage";visible:win.hasFeature("writing");Layout.preferredHeight:24;topPadding:0;bottomPadding:0;text:backend.writing.busy?qsTr("Checking…"):qsTr("Fix my message");enabled:win.publicReady&&composer.text.trim().length>0&&composer.text.length<=8000;onClicked:backend.writing.fix(composer.text)}
                        ToolButton {objectName:"undoSpelling";Layout.preferredHeight:24;topPadding:0;bottomPadding:0;visible:win.correctionAfter.length>0&&composer.text===win.correctionAfter;text:qsTr("Undo spelling correction");onClicked:{win.skipAutoCorrection=true;composer.text=win.correctionBefore;composer.cursorPosition=composer.text.length;win.correctionAfter=""}}
                    }
                    RowLayout {Layout.fillWidth:true;visible:backend.jokerSync.status.length>0
                        PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:backend.jokerSync.status}
                        ToolButton {objectName:"retryJokerSync";text:qsTr("Retry");visible:!backend.jokerSync.busy;onClicked:backend.jokerSync.retry()}
                    }
                    PlainLabel {Layout.fillWidth:true;visible:backend.writing.status.length>0;text:backend.writing.status;wrapMode:Text.Wrap;textFormat:Text.PlainText;font.pixelSize:12;color:look.colors.muted}
                    RowLayout {Layout.fillWidth:true
                    Item {Layout.fillWidth:true}
                    ToolButton {id:mediaShortcut;objectName:"composerMedia";Layout.preferredHeight:24;topPadding:2;bottomPadding:2;Material.foreground:look.colors.yellow;contentItem:PlainLabel {text:mediaShortcut.text;color:look.colors.yellow;opacity:mediaShortcut.enabled?1:.5;verticalAlignment:Text.AlignVCenter}text:qsTr("Make pictures and videos");visible:win.hasFeature("media")&&(!backend.personalService||backend.app.available);enabled:win.publicReady&&backend.app.available;onClicked:appDialogs.openMedia()}
                    }
                    RowLayout {
                        Layout.fillWidth:true;spacing:4
                    ToolButton {objectName:"composerEmoji";text:"☺";Accessible.name:qsTr("Insert emoji");ToolTip.text:qsTr("Insert emoji");ToolTip.visible:hovered;onClicked:emojiAction.trigger()}
                        ChipButton {appearance:win.appearance;neonEnabled:look.neon;neon:look.accent;textInk:look.foreground;objectName:"attachButton";visible:win.hasFeature("attachments");text:qsTr("Attach");enabled:win.publicReady && controls.files.length<10;onClicked:controls.chooseFile()}
                        ToolButton {objectName:"dictateButton";visible:win.hasFeature("dictation");text:controls.recording?qsTr("Finish dictation"):qsTr("Dictate");Accessible.name:text;display:AbstractButton.IconOnly;icon.source:"qrc:/stinger/microphone.svg";icon.width:22;icon.height:22;icon.color:controls.recording?look.colors.red:look.foreground;ToolTip.text:text;ToolTip.visible:hovered||activeFocus;enabled:win.publicReady || controls.recording;onClicked:controls.recording?controls.finishRecording():controls.startRecording()}
                        ChipButton {appearance:win.appearance;neonEnabled:look.neon;neon:look.accent;textInk:look.foreground;objectName:"modelsButton";visible:controls.modelsAvailable&&!backend.busy;text:controls.currentLabel.length>0?controls.currentLabel:qsTr("Models");Layout.maximumWidth:win.width<700?110:160;enabled:win.publicReady;onClicked:{modelDialog.preferSaved=false;modelDialog.open();controls.refreshModels()}}
                        Item {Layout.fillWidth:true}
                        ChipButton {appearance:win.appearance;neonEnabled:look.neon;neon:look.accent;textInk:look.foreground;objectName:"stop";text:qsTr("Stop");visible:backend.busy;enabled:backend.connected && backend.busy && (backend.sessionAction!=="compact" || backend.gpuWait.length>0);onClicked:backend.stop();Material.roundedScale:win.appearance.radius}
                        ChipButton {appearance:win.appearance;neonEnabled:look.neon;neon:look.signal;textInk:look.foreground;id:sendButton;main:true;ink:look.signalForeground;objectName:"send";text:qsTr("Send");visible:!backend.busy;enabled:win.publicReady && (composer.text.trim().length>0 || controls.files.length>0);highlighted:true;onClicked:win.sendMessage();Material.accent:look.signal;Material.roundedScale:win.appearance.radius
                            contentItem:PlainLabel {text:sendButton.text;color:sendButton.enabled?look.signalForeground:win.appearance.foreground;opacity:sendButton.enabled?1:.5;horizontalAlignment:Text.AlignHCenter;verticalAlignment:Text.AlignVCenter}
                        }
                    }
                    RowLayout {visible:controls.recording || controls.speaking
                        ChipButton {appearance:win.appearance;text:qsTr("Cancel recording");visible:controls.recording;onClicked:controls.cancelRecording()}
                        ChipButton {appearance:win.appearance;text:qsTr("Stop audio");visible:controls.speaking;onClicked:controls.stopSpeech()}
                    }
                }
            }
            Rectangle {id:compactFooter;objectName:"compactNavigation";visible:!win.wideChats;Layout.fillWidth:true;Layout.preferredHeight:!win.wideChats?navigation.implicitHeight:0;color:look.colors.lighter_background;radius:18}
            }
        }
    }
    ColumnLayout {
        id:navigation;objectName:"chatNavigation";parent:win.wideChats?sidebarFooter:compactFooter;width:parent.width;spacing:4
        LayoutMirroring.enabled:win.rightToLeft;LayoutMirroring.childrenInherit:true
        GridLayout {Layout.fillWidth:true;columns:win.wideChats?2:backend.releaseBuild?3:backend.jokerMode?3:5;columnSpacing:6;rowSpacing:4
            GlowButton {appearance:look;reducedMotion:backend.reducedMotion;compact:true;objectName:"compactNewChat";visible:!win.wideChats;Layout.fillWidth:true;text:qsTr("New chat");enabled:win.canSwitchChat;onClicked:win.backend.newChat()}
            GlowButton {appearance:look;reducedMotion:backend.reducedMotion;compact:!win.wideChats;objectName:"privateButton";visible:win.hasFeature("private")&&privateController.enabled;Layout.fillWidth:true;text:qsTr("Private");enabled:!win.controls.working&&!backend.app.working&&!win.controls.recording;onClicked:privateDialog.open()}
            GlowButton {appearance:look;reducedMotion:backend.reducedMotion;compact:!win.wideChats;objectName:"tasksButton";visible:win.hasFeature("tasks");Layout.fillWidth:true;text:qsTr("Tasks");onClicked:{tasksDrawer.open();win.backend.refreshTasks()}}
            GlowButton {appearance:look;reducedMotion:backend.reducedMotion;compact:!win.wideChats;objectName:"jokerToggle";Layout.fillWidth:true;text:qsTr("Joker");checkable:true;checked:backend.jokerMode;onClicked:{backend.jokerMode=!backend.jokerMode;if(backend.jokerMode)backend.jokerSound.play();else backend.jokerSound.stop()}ToolTip.visible:hovered;ToolTip.text:qsTr("Joker colors and optional interface laugh")}
            GlowButton {appearance:look;reducedMotion:backend.reducedMotion;compact:!win.wideChats;objectName:"moreButton";Layout.fillWidth:true;text:qsTr("More");onClicked:chatMenu.open()}
            GlowButton {appearance:look;reducedMotion:backend.reducedMotion;compact:!win.wideChats;objectName:"jokerLaunchpad";visible:backend.jokerMode;enabled:backend.jokerMode;Layout.fillWidth:true;Layout.columnSpan:win.wideChats?2:1;text:qsTr("Joker Prank Lab");onClicked:{if(backend.jokerMode)jokerDeck.open()}}
        }
        ColumnLayout {Layout.fillWidth:true;spacing:2
            ToolButton {id:contextMeter;objectName:"contextMeter";Layout.fillWidth:true;Layout.preferredHeight:18;topPadding:0;bottomPadding:0;leftPadding:4;rightPadding:4;font.pixelSize:10;opacity:.7
                text:backend.sessionAction==="compact"?qsTr("Compacting conversation…"):backend.contextPercent<0?qsTr("Context · waiting for usage"):backend.contextInfo.tokens!==undefined&&backend.contextInfo.window>0?qsTr("Context · %1 / %2 tokens").arg(backend.contextInfo.tokens.toLocaleString(Qt.locale(),'f',0)).arg(backend.contextInfo.window.toLocaleString(Qt.locale(),'f',0)):qsTr("Context · %1% to compaction").arg(Math.round(backend.contextPercent))
                contentItem:PlainText {text:contextMeter.text;font:contextMeter.font;color:look.foreground;elide:Text.ElideRight;verticalAlignment:Text.AlignVCenter;horizontalAlignment:Text.AlignLeft}
                ToolTip.visible:hovered;ToolTip.text:text+"\n"+(backend.contextInfo.limit>0?qsTr("Estimated usage. Automatic compaction at %1 tokens; the meter shows progress toward that point.").arg(backend.contextInfo.limit):qsTr("Usage toward automatic compaction"));enabled:backend.connected&&backend.sessionKnown;onClicked:sessionDialog.open()
            }
            ProgressBar {objectName:"contextBar";opacity:.5;Layout.preferredHeight:2;Layout.fillWidth:true;from:0;to:100;value:Math.max(0,backend.contextPercent);indeterminate:backend.sessionAction==="compact";visible:backend.contextPercent>=0||indeterminate}
        }
    }
    Action {id:activityAction;objectName:"activityAction";text:qsTr("Activity and context");onTriggered:{chatMenu.close();activityPanel.expanded=!activityPanel.expanded}}
    Action {id:autoCorrectAction;property string capability:"writing";objectName:"autoCorrectAction";text:qsTr("Correct spelling as I type");checkable:true;checked:backend.writing.autoCorrect;onTriggered:{chatMenu.close();backend.writing.autoCorrect=!backend.writing.autoCorrect}}
    Action {id:reducedMotionAction;objectName:"reducedMotionAction";text:qsTr("Reduce motion");checkable:true;checked:backend.reducedMotion;onTriggered:{chatMenu.close();backend.reducedMotion=!backend.reducedMotion}}
    Action {id:autoReadAction;property string capability:"read_aloud";objectName:"autoReadAction";text:qsTr("Read new answers automatically");checkable:true;checked:controls.autoRead;enabled:!privateDialog.visible;onTriggered:{chatMenu.close();controls.autoRead=!controls.autoRead}}
    Action {id:renameChatAction;objectName:"renameChatAction";text:qsTr("Rename chat");enabled:win.publicReady && history.currentIndex>=0;onTriggered:{chatMenu.close();win.renameSavedChat(backend.currentChat,history.currentText)}}
    Action {id:deleteChatAction;objectName:"deleteChatAction";text:qsTr("Delete chat…");enabled:win.publicReady && history.currentIndex>=0 && composer.text.length===0 && controls.files.length===0;onTriggered:{chatMenu.close();win.deleteSavedChat(backend.currentChat,history.currentText)}}
    Action {id:projectAction;property string capability:"projects";objectName:"projectAction";text:qsTr("Choose project…");enabled:win.publicReady;onTriggered:{chatMenu.close();projectChoice.currentIndex=backend.projects.indexOf(backend.project)+1;projectDialog.open()}}
    Action {id:newProjectAction;property string capability:"projects";objectName:"newProjectAction";text:qsTr("New project…");enabled:win.publicReady;onTriggered:{chatMenu.close();newProjectDialog.open()}}
    Action {id:sessionAction;property string capability:"session";objectName:"sessionAction";text:qsTr("Chat options");enabled:backend.featuresAvailable&&backend.connected;onTriggered:{chatMenu.close();sessionDialog.open()}}
    Action {id:pagesAction;property string capability:"gags";objectName:"pagesAction";text:qsTr("Saved pages");enabled:win.publicReady&&backend.app.available;onTriggered:{chatMenu.close();pagesDialog.open()}}
    Action {id:settingsAction;property string capability:"settings";objectName:"settingsAction";text:qsTr("Settings");enabled:win.publicReady&&backend.app.available;onTriggered:{chatMenu.close();appDialogs.openSettings()}}
    Action {id:instructionsAction;property string capability:"instructions";objectName:"instructionsAction";text:qsTr("Instructions");enabled:win.publicReady&&backend.app.available;onTriggered:{chatMenu.close();if(backend.releaseBuild)runtimeSetup.showSection("instructions");else appDialogs.openFiles("instructions")}}
    Action {id:notesAction;property string capability:"notes";objectName:"notesAction";text:qsTr("Notes");enabled:win.publicReady&&backend.app.available;onTriggered:{chatMenu.close();appDialogs.openFiles("notes")}}
    Action {id:prankLabAction;objectName:"prankLabAction";text:qsTr("Joker Prank Lab");enabled:backend.jokerMode&&win.visible&&!privateDialog.visible;onTriggered:{chatMenu.close();jokerDeck.open()}}
    Action {id:mediaAction;property string capability:"media";objectName:"mediaAction";text:qsTr("Make pictures and videos");enabled:win.publicReady&&backend.app.available;onTriggered:{chatMenu.close();appDialogs.openMedia()}}
    Action {id:browseFilesAction;property string capability:"workspace";objectName:"browseFilesAction";text:qsTr("Browse files");enabled:win.publicReady&&backend.app.available;onTriggered:{chatMenu.close();workspaceDialog.open()}}
    Action {id:desktopToolsAction;property string capability:"desktop";objectName:"desktopToolsAction";text:qsTr("PC tools");enabled:win.publicReady&&backend.app.available;onTriggered:{chatMenu.close();desktopToolsDialog.open()}}
    Action {id:skillsAction;property string capability:"skills";objectName:"skillsAction";text:qsTr("Manage skills");enabled:win.publicReady&&backend.app.available;onTriggered:{chatMenu.close();appDialogs.openSkills()}}
    Action {id:capabilitiesAction;objectName:"capabilitiesAction";text:qsTr("Tools & Skills");enabled:win.publicReady;onTriggered:{chatMenu.close();capabilityDialog.open();backend.catalog.refresh()}}
    Action {id:runtimeSetupAction;objectName:"runtimeSetupAction";text:qsTr("Model server…");enabled:win.publicReady;onTriggered:{chatMenu.close();runtimeSetup.showSection("connection")}}
    Action {id:toolSetupAction;objectName:"toolSetupAction";text:qsTr("Shared folders and tools");enabled:win.publicReady;onTriggered:{chatMenu.close();runtimeSetup.showSection("tools")}}
    RuntimeSetupDialog {id:runtimeSetup;theme:win.appearance;setup:backend.setup;controls:win.controls;available:win.publicReady}
    TerminalMenu {id:chatMenu;objectName:"terminalMenu";theme:win.appearance;rightToLeft:win.rightToLeft;actions:[activityAction,autoCorrectAction,reducedMotionAction,autoReadAction,renameChatAction,deleteChatAction,projectAction,newProjectAction,sessionAction,pagesAction,settingsAction,instructionsAction,notesAction].concat(backend.releaseBuild?[runtimeSetupAction,toolSetupAction]:[],backend.jokerMode?[prankLabAction]:[],[mediaAction,browseFilesAction,desktopToolsAction,skillsAction,capabilitiesAction]).filter(action=>!action.capability||win.hasFeature(action.capability))}
    Connections {target:backend;function onChanged(){if(!backend.jokerMode)jokerDeck.close()}}
    JokerDeck {onStudioRequested:maker=>appDialogs.openMedia(maker);id:jokerDeck;objectName:"jokerDeck";backend:win.backend;theme:win.appearance;rightToLeft:win.rightToLeft}
    Action {id:emojiAction;objectName:"emojiAction";text:qsTr("Emoji…");enabled:win.visible&&!privateDialog.visible;onTriggered:{emojiPicker.originalText=composer.text;emojiPicker.selectionStart=composer.selectionStart;emojiPicker.selectionEnd=composer.selectionEnd;emojiPicker.open()}}
    Connections { target: controls
        function onTranscribed(text) { composer.text+=(composer.text.length>0?"\n":"")+text; composer.forceActiveFocus() }
    }
    StingerDialog {
        id:recoveredDialog;objectName:"recoveredDraftsDialog";theme:win.appearance;rightToLeft:win.rightToLeft
        title:qsTr("Unsent message")
        contentItem:ColumnLayout {
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Your current draft is unchanged. This message was not accepted; you can copy it or use it when the composer is empty.")}
            ScrollView {Layout.fillWidth:true;Layout.fillHeight:true;contentWidth:availableWidth
                TextArea {objectName:"recoveredDraftText";readOnly:true;selectByMouse:true;textFormat:TextEdit.PlainText;wrapMode:TextEdit.Wrap;text:win.recoveredDrafts.length?win.recoveredDrafts[0]:""}
            }
            RowLayout {
                ChipButton {appearance:win.appearance;objectName:"restoreRecoveredDraft";text:qsTr("Use in composer");enabled:composer.text.length===0&&win.recoveredDrafts.length>0;onClicked:{composer.text=win.recoveredDrafts[0];win.recoveredDrafts=win.recoveredDrafts.slice(1);if(!win.recoveredDrafts.length)recoveredDialog.close()}}
                ChipButton {appearance:win.appearance;text:qsTr("Discard");onClicked:{win.recoveredDrafts=win.recoveredDrafts.slice(1);if(!win.recoveredDrafts.length)recoveredDialog.close()}}
                ChipButton {appearance:win.appearance;text:qsTr("Close");onClicked:recoveredDialog.close()}
            }
        }
    }
    Connections {target:backend;function onRecoverDraft(text){if(composer.text.length===0)composer.text=text;else win.recoveredDrafts=win.recoveredDrafts.concat([text])}}
    Dialog {
        Overlay.modal:Rectangle {color:look.neon?"#c00a0814":win.Material.backgroundDimColor}
        id:linkDialog;objectName:"linkDialog";focus:true;modal:true;anchors.centerIn:Overlay.overlay;width:Math.min(win.width-40,560);title:qsTr("Open this web address?")
        Material.theme:win.appearance.light?Material.Light:Material.Dark;Material.background:win.appearance.background;Material.foreground:win.appearance.foreground;Material.accent:win.appearance.accent
        background:Rectangle {color:win.appearance.background;radius:win.appearance.radius;border.color:look.neon?look.accent:"transparent"}
        onClosed:win.backend.cancelLink()
        contentItem:ColumnLayout {
            PlainLabel {Layout.fillWidth:true;text:qsTr("Your browser will visit this address only after you choose Open.");wrapMode:Text.Wrap;textFormat:Text.PlainText}
            ScrollView {Layout.fillWidth:true;Layout.preferredHeight:120
                TextArea {objectName:"linkAddress";readOnly:true;selectByMouse:true;text:win.backend.pendingLink;textFormat:TextEdit.PlainText;wrapMode:TextEdit.Wrap}
            }
        }
        footer:DialogButtonBox {
            ChipButton {appearance:win.appearance;objectName:"openLinkButton";text:qsTr("Open");enabled:win.publicReady && win.backend.pendingLink.length>0;DialogButtonBox.buttonRole:DialogButtonBox.AcceptRole}
            ChipButton {appearance:win.appearance;objectName:"cancelLinkButton";text:qsTr("Cancel");DialogButtonBox.buttonRole:DialogButtonBox.RejectRole}
            onAccepted:win.backend.openPendingLink()
            onRejected:win.backend.cancelLink()
        }
    }
    Dialog {
        Overlay.modal:Rectangle {color:look.neon?"#c00a0814":win.Material.backgroundDimColor}
        id:videoDialog;objectName:"videoDialog";anchors.centerIn:Overlay.overlay;modal:true;width:Math.min(win.width-20,1100);height:win.height-20;title:qsTr("Video");standardButtons:Dialog.Close
        background:Rectangle {color:win.appearance.background;border.color:look.neon?look.accent:win.appearance.colors.selection;radius:win.appearance.radius}
        Material.accent:win.appearance.accent
        onAboutToHide:backend.video.close()
        ColumnLayout {anchors.fill:parent;LayoutMirroring.enabled:win.rightToLeft;LayoutMirroring.childrenInherit:true
            VideoOutput {id:publicVideo;objectName:"publicVideoOutput";Layout.fillWidth:true;Layout.fillHeight:true;fillMode:VideoOutput.PreserveAspectFit;Component.onCompleted:backend.video.setVideoSink(videoSink)}
            PlainLabel {Layout.fillWidth:true;text:backend.video.status;textFormat:Text.PlainText;wrapMode:Text.Wrap}
            Slider {Layout.fillWidth:true;from:0;to:backend.video.duration;value:backend.video.position;enabled:backend.video.ready;onMoved:backend.video.seek(value)}
            RowLayout {
                ChipButton {appearance:win.appearance;objectName:"playPublicVideo";text:backend.video.playing?qsTr("Pause"):qsTr("Play");enabled:backend.video.ready;onClicked:backend.video.playing?backend.video.pause():backend.video.play()}
                ChipButton {appearance:win.appearance;objectName:"mutePublicVideo";text:backend.video.muted?qsTr("Turn sound on"):qsTr("Mute");enabled:backend.video.ready;onClicked:backend.video.muted=!backend.video.muted}
            }
        }
    }
    Dialog {
        Overlay.modal:Rectangle {color:look.neon?"#c00a0814":win.Material.backgroundDimColor}
        id:pictureDialog;objectName:"pictureDialog";property string pictureSource:""
        anchors.centerIn:Overlay.overlay;modal:true;width:Math.min(win.width-20,1200);height:win.height-20;title:qsTr("Picture preview");standardButtons:Dialog.Close
        background:Rectangle {color:win.appearance.background;border.color:look.neon?look.accent:win.appearance.colors.selection;radius:win.appearance.radius}
        Material.accent:win.appearance.accent
        onClosed:pictureSource=""
        contentItem:ColumnLayout {
            Image {Layout.fillWidth:true;Layout.fillHeight:true;source:pictureDialog.pictureSource;fillMode:Image.PreserveAspectFit;asynchronous:true;cache:false}
            ChipButton {appearance:win.appearance;objectName:"copyPreviewPicture";text:qsTr("Copy picture");onClicked:backend.copyPicture(pictureDialog.pictureSource)}
        }
    }
    StingerDialog {
        id:fixDialog;objectName:"fixMessageDialog";theme:win.appearance;title:qsTr("Review your message")
        property string original:"";property string replacement:""
        onClosed:{original="";replacement=""}
        contentItem:ColumnLayout {
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:composer.text===fixDialog.original?qsTr("Check that the meaning is still yours before applying."):qsTr("Your draft changed while it was being checked. Close and check the new draft.")}
            ScrollView {Layout.fillWidth:true;Layout.fillHeight:true
                TextArea {objectName:"fixedMessageText";text:fixDialog.replacement;readOnly:true;selectByMouse:true;wrapMode:TextEdit.Wrap;textFormat:TextEdit.PlainText}
            }
            RowLayout {
                ChipButton {appearance:win.appearance;objectName:"applyFixedMessage";text:qsTr("Use correction");enabled:composer.text===fixDialog.original && !privateDialog.visible;onClicked:{win.correctionBefore=composer.text;composer.text=fixDialog.replacement;win.correctionAfter=composer.text;win.skipAutoCorrection=true;fixDialog.close();composer.forceActiveFocus()}}
                ChipButton {appearance:win.appearance;text:qsTr("Keep original");onClicked:fixDialog.close()}
            }
        }
    }
    Dialog {
        Overlay.modal:Rectangle {color:look.neon?"#c00a0814":win.Material.backgroundDimColor}
        id:modelDialog;property bool preferSaved:false;property string seenModels:"";onAboutToShow:syncSelection(true);function syncSelection(force){let signature=JSON.stringify(controls.models)+controls.currentModel;if(force||signature!==seenModels){seenModels=signature;modelChoice.currentIndex=modelChoice.indexOfValue(preferSaved?backend.savedChatModel:controls.currentModel)}}
        Connections {target:controls;function onChanged(){if(!controls.working)modelDialog.syncSelection(false)}}
        objectName:"modelDialog";anchors.centerIn:Overlay.overlay;modal:true;width:Math.min(win.width-40,560);title:qsTr("Chat model");standardButtons:Dialog.Close
        ColumnLayout { anchors.fill:parent;LayoutMirroring.enabled:win.rightToLeft;LayoutMirroring.childrenInherit:true
            PlainLabel {Layout.fillWidth:true;text:qsTr("Current: %1").arg(controls.currentLabel || qsTr("Not checked"));wrapMode:Text.Wrap;textFormat:Text.PlainText}
            PlainComboBox {id:modelChoice;objectName:"modelChoice";Layout.fillWidth:true;model:controls.models;textRole:"label";valueRole:"name";enabled:!controls.working}
            PlainLabel {Layout.fillWidth:true;text:modelChoice.currentIndex>=0?controls.models[modelChoice.currentIndex].problem || "":"";textFormat:Text.PlainText;wrapMode:Text.Wrap;visible:text.length>0}
            PlainLabel {Layout.fillWidth:true;text:backend.connected?controls.status:qsTr("Connect your assistant to see available models.");textFormat:Text.PlainText;wrapMode:Text.Wrap}
            RowLayout {
                ChipButton {appearance:win.appearance;objectName:"switchModel";text:qsTr("Use selected model");enabled:win.publicReady && !controls.serverBusy && modelChoice.currentValue!==controls.currentModel && modelChoice.currentIndex>=0 && !controls.models[modelChoice.currentIndex].problem;onClicked:controls.switchModel(modelChoice.currentValue)}
                ChipButton {appearance:win.appearance;text:qsTr("Refresh");enabled:win.publicReady;onClicked:controls.refreshModels()}
            }
            ChipButton {appearance:win.appearance;visible:backend.releaseBuild;text:qsTr("Connect to a running model…");enabled:win.publicReady;onClicked:{modelDialog.close();runtimeSetup.showSection("connection")}}
            ChipButton {appearance:win.appearance;objectName:"modelFoldersButton";text:qsTr("Model folders…");enabled:win.publicReady;onClicked:{modelDialog.close();modelFoldersDialog.open()}}
            PlainLabel {Layout.fillWidth:true;visible:backend.savedChatModel.length>0;text:qsTr("Last used in this chat: %1").arg(backend.savedChatModel);wrapMode:Text.Wrap;textFormat:Text.PlainText}
            PlainLabel {Layout.fillWidth:true;text:qsTr("Switching can take several minutes. Your conversation stays here.");wrapMode:Text.Wrap;opacity:.7}
        }
    }
    ModelFoldersDialog {id:modelFoldersDialog;objectName:"modelFoldersDialog";theme:win.appearance;controls:win.controls;available:win.publicReady;llamaServerSetup:backend.releaseBuild;rightToLeft:win.rightToLeft}
    Connections { target: backend
        function onTaskSaved() { taskInstruction.clear() }
        property string previousChat:""
        function onChanged() {
            history.currentIndex=history.indexOfValue(win.backend.currentChat)
            if(previousChat!==win.backend.currentChat){previousChat=win.backend.currentChat;win.backend.cancelLink();conversation.following=true}
            if(!win.publicReady || !win.visible)win.backend.cancelLink()
            if(win.backend.pendingLink.length>0)linkDialog.open();else linkDialog.close()
            conversation.settlePosition()
        }
        function onLiveReplyChanged(){conversation.settlePosition()}
    }
    SessionDialog {id:sessionDialog;objectName:"sessionDialog";backend:win.backend;theme:win.appearance;rightToLeft:win.rightToLeft}
    EmojiPicker {
        id:emojiPicker;objectName:"emojiPicker";theme:win.appearance;rightToLeft:win.rightToLeft
        property string originalText:""
        property int selectionStart:0
        property int selectionEnd:0
        onClosed:originalText=""
        onChosen:function(emoji){
            if(!win.visible||privateDialog.visible)return;
            const unchanged=composer.text===originalText
            const position=unchanged?selectionStart:composer.cursorPosition
            if(unchanged)composer.remove(selectionStart,selectionEnd)
            composer.insert(position,emoji);
            composer.cursorPosition=position+emoji.length;composer.forceActiveFocus()
        }
    }
    PagesDialog {id:pagesDialog;objectName:"pagesDialog";app:win.backend.app;personalService:backend.personalService;theme:win.appearance;rightToLeft:win.rightToLeft}
    Connections {target:win.backend;function onChanged(){if(!win.backend.sessionKnown||win.backend.uncertain)sessionDialog.close()}}
    WorkspaceDialog {id:workspaceDialog;objectName:"workspaceDialog";backend:win.backend;theme:win.appearance;rightToLeft:win.rightToLeft}
    DesktopToolsDialog {id:desktopToolsDialog;objectName:"desktopToolsDialog";backend:win.backend;theme:win.appearance;rightToLeft:win.rightToLeft}
    AppDialogs {onVideoRequested:function(url){videoDialog.open();backend.video.open(url)}id:appDialogs;objectName:"appDialogs";anchors.fill:parent;backend:win.backend;theme:win.appearance;rightToLeft:win.rightToLeft}
    CapabilityDialog {
        id:capabilityDialog;theme:win.appearance;rightToLeft:win.rightToLeft
        catalogState:win.backend.catalog.state;statusText:win.backend.catalog.status
        scopeText:win.backend.catalog.scope;entries:win.backend.catalog.entries
        onRefreshRequested:win.backend.catalog.refresh()
    }
    JobDialogs {id:jobDialogs;objectName:"jobDialogs";anchors.fill:parent;backend:win.backend;theme:win.appearance;rightToLeft:win.rightToLeft}
    Drawer {
        Overlay.modal:Rectangle {color:look.neon?"#c00a0814":win.Material.backgroundDimColor}
        id: tasksDrawer; objectName: "tasksDrawer"
        property bool adding:false
        Timer {interval:5000;repeat:true;running:tasksDrawer.visible && backend.jobs.available;onTriggered:backend.refreshTasks()}
        background:Rectangle {color:win.appearance.background;border.color:look.neon?look.accent:win.appearance.colors.selection}
        Material.theme: win.appearance.light ? Material.Light : Material.Dark
        Material.foreground: win.appearance.foreground
        Material.background: win.appearance.background
        Material.accent: win.appearance.accent
        edge: win.rightToLeft ? Qt.LeftEdge : Qt.RightEdge
        width: Math.min(win.width - 24, 520); height: win.height
        ColumnLayout {
            anchors.fill: parent; anchors.margins: 20; spacing: win.height<650?6:12
            PlainLabel { text: qsTr("Tasks"); font.pixelSize: 24; font.bold: true }
            ChipButton {appearance:win.appearance;objectName:"toggleTaskEntry";text:tasksDrawer.adding?qsTr("Hide new task"):qsTr("New task…");onClicked:tasksDrawer.adding=!tasksDrawer.adding}
            ColumnLayout {visible:tasksDrawer.adding;Layout.fillWidth:true
            PlainLabel { objectName:"taskWorkerNote"; visible:win.height>=650; Layout.fillWidth:true; wrapMode:Text.Wrap; text:qsTr("Tasks run in a separate workspace, independently of this chat. The scope below controls file and web access.") }
            PlainLabel { Layout.fillWidth: true; wrapMode: Text.Wrap; text: win.height<650?qsTr("Public tasks run separately from chat. Review completed results."):qsTr("Public assignments. Completed means the assistant reported a result; review its evidence.") }
            ScrollView { Layout.fillWidth: true; Layout.preferredHeight: win.height<650?60:90
                TextArea { id: taskInstruction; objectName: "taskInstruction"; placeholderText: qsTr("Describe a task…"); wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText }
            }
            PlainComboBox { id: scope; objectName:"taskScope"; Layout.fillWidth: true; model: [qsTr("Read local files only"),qsTr("Work in a separate task folder"),qsTr("Research the web only"),qsTr("Make pictures and short videos")] }
            PlainLabel {visible:scope.currentIndex===3;Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Public pictures and short videos are saved in this task’s folder. This may use the graphics card.")}
            }
            RowLayout {
                ChipButton {visible:tasksDrawer.adding;appearance:win.appearance; objectName:"addTaskButton"; text: qsTr("Add task"); enabled: !backend.taskBusy && taskInstruction.text.trim().length>0; onClicked: backend.addTask(taskInstruction.text,["read-only","workspace","research","pictures"][scope.currentIndex]); Material.roundedScale: win.appearance.radius }
                ChipButton {appearance:win.appearance; text: qsTr("Refresh"); enabled: !backend.taskBusy; onClicked: backend.refreshTasks(); Material.roundedScale: win.appearance.radius }
                ChipButton {appearance:win.appearance; text: qsTr("Close"); onClicked: tasksDrawer.close(); Material.roundedScale: win.appearance.radius }
            }
            ChipButton {appearance:win.appearance;objectName:"repeatingJobsButton";text:qsTr("Repeating jobs…");onClicked:jobDialogs.openRepeats()}
            PlainLabel { Layout.fillWidth: true; wrapMode: Text.Wrap; text: backend.taskStatus; textFormat: Text.PlainText }
            ListView {
                Layout.fillWidth: true; Layout.fillHeight: true; clip: true; spacing: 16
                objectName:"taskList"; model: backend.taskModel
                ScrollBar.vertical: ScrollBar { }
                delegate: Column {
                    id:jobRow
                    required property var entry
                    property bool expanded:false
                    readonly property var modelData:entry
                    width: ListView.view.width - 16; spacing: 6
                    PlainLabel { width: parent.width; wrapMode: Text.Wrap; text: parent.modelData.instruction; textFormat: Text.PlainText; font.bold: true }
                    PlainLabel { text: win.taskState(parent.modelData.state) + " · " + parent.modelData.scope; color: win.appearance.accent; textFormat: Text.PlainText }
                    PlainLabel {width:parent.width;wrapMode:Text.Wrap;objectName:"jobProgressSummary";text:parent.modelData.total>0?qsTr("Step %1 · %2 of %3 items done").arg(parent.modelData.step).arg(parent.modelData.done).arg(parent.modelData.total):qsTr("%1 steps").arg(parent.modelData.step_count)}
                    PlainLabel {width:parent.width;wrapMode:Text.Wrap;text:qsTr("Updated %1").arg(new Date(parent.modelData.updated*1000).toLocaleString());opacity:.65;font.pixelSize:12}
                    PlainLabel { width: parent.width; wrapMode: Text.Wrap; text: parent.modelData.progress; textFormat: Text.PlainText }
                    ChipButton {appearance:win.appearance; text: qsTr("Read report"); visible: parent.modelData.evidence.length>0; enabled: !backend.taskBusy; onClicked: { backend.readReport(parent.modelData.target); reportDialog.open() } Material.roundedScale: win.appearance.radius }
                    ChipButton {appearance:win.appearance;objectName:"showChecklist";text:qsTr("Checklist and progress…");enabled:backend.jobs.available&&!backend.jobs.busy;onClicked:jobDialogs.showChecklist(parent.modelData.id,parent.modelData.instruction)}
                    ChipButton {appearance:win.appearance;objectName:"answerJob";text:qsTr("Answer or follow up…");visible:["blocked","completed","failed","cancelled"].indexOf(parent.modelData.state)>=0;enabled:backend.jobs.available&&!backend.jobs.busy;onClicked:jobDialogs.answer(parent.modelData.target,parent.modelData.instruction)}
                    ChipButton {appearance:win.appearance; text: qsTr("Request stop"); visible: ["queued","running","blocked","uncertain"].indexOf(parent.modelData.state)>=0; enabled: !backend.taskBusy; onClicked: backend.stopTask(parent.modelData.target); Material.roundedScale: win.appearance.radius }
                    ChipButton {appearance:win.appearance;objectName:"toggleJobSteps";text:jobRow.expanded?qsTr("Hide steps"):qsTr("Show %1 steps").arg(jobRow.modelData.steps.length);onClicked:jobRow.expanded=!jobRow.expanded}
                    Loader {
                        width:parent.width;active:jobRow.expanded;visible:active
                        sourceComponent:Column {
                            width:jobRow.width;spacing:12
                            Repeater {
                                model:jobRow.modelData.steps
                                delegate:Column {
                                    required property var modelData
                                    width:jobRow.width;spacing:4
                                    PlainLabel {width:parent.width;wrapMode:Text.Wrap;text:qsTr("Step %1 · %2").arg(parent.modelData.n).arg(win.taskState(parent.modelData.state));font.bold:true}
                                    PlainLabel {width:parent.width;wrapMode:Text.Wrap;textFormat:Text.PlainText;text:parent.modelData.instruction}
                                    PlainLabel {width:parent.width;wrapMode:Text.Wrap;textFormat:Text.PlainText;text:parent.modelData.progress}
                                    ChipButton {appearance:win.appearance;objectName:"stepReport";text:qsTr("Read report");visible:parent.modelData.evidence.length>0;enabled:!backend.taskBusy;onClicked:{backend.readReport(parent.modelData.id);reportDialog.open()}}
                                    ChipButton {appearance:win.appearance;objectName:"stopJobStep";text:qsTr("Request stop");visible:["queued","running","blocked","uncertain"].indexOf(parent.modelData.state)>=0;enabled:!backend.taskBusy;onClicked:backend.stopTask(parent.modelData.id)}
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    Dialog {
        Overlay.modal:Rectangle {color:look.neon?"#c00a0814":win.Material.backgroundDimColor}
        id:privateDialog;onAboutToShow:emojiPicker.close();objectName:"privateDialog";anchors.centerIn:Overlay.overlay;modal:true;width:Math.min(win.width-16,1000);height:Math.min(win.height-16,760);padding:0
        onVisibleChanged:{if(visible && (!win.hasFeature("private")||!win.privateController.enabled)){close();return;}backend.setPublicSuppressed(visible || !win.visible);if(visible){recoveredDialog.close();modelFoldersDialog.close();modelDialog.close();fixDialog.close();pictureDialog.close();videoDialog.close();newProjectDialog.close();capabilityDialog.close();appDialogs.closeAll();chatMenu.close();jokerDeck.close();emojiPicker.close()}}
        closePolicy:Popup.NoAutoClose
        contentItem:PrivatePane {controller:win.privateController}
        footer:ChipButton {appearance:win.appearance;objectName:"privateClose";text:qsTr("Lock and close private view");onClicked:{win.privateController.lock();privateDialog.close()}}
    }
    Menu {
        id:sidebarMenu;objectName:"chatContextMenu";width:220;padding:6
        Material.theme:win.appearance.light?Material.Light:Material.Dark
        Material.background:win.appearance.background;Material.foreground:win.appearance.foreground;Material.accent:win.appearance.accent
        background:Rectangle {color:win.appearance.background;radius:win.appearance.radius;border.color:look.neon?look.accent:win.appearance.colors.selection}
        property string chatId:""
        property string chatTitle:""
        MenuItem {objectName:"sidebarRenameChat";text:qsTr("Rename chat");enabled:win.canSwitchChat;onTriggered:win.renameSavedChat(sidebarMenu.chatId,sidebarMenu.chatTitle)}
        MenuItem {objectName:"sidebarDeleteChat";text:qsTr("Delete chat…");enabled:win.canSwitchChat;onTriggered:win.deleteSavedChat(sidebarMenu.chatId,sidebarMenu.chatTitle)}
        onClosed:{chatId="";chatTitle=""}
    }
    Dialog {
        Overlay.modal:Rectangle {color:look.neon?"#c00a0814":win.Material.backgroundDimColor}
        id:renameDialog;objectName:"renameChatDialog";property string chatId:"";focus:true;anchors.centerIn:Overlay.overlay;modal:true;width:Math.min(win.width-40,480);title:qsTr("Rename chat");standardButtons:Dialog.Save|Dialog.Cancel
        Material.theme:win.appearance.light?Material.Light:Material.Dark;Material.background:win.appearance.background;Material.foreground:win.appearance.foreground;Material.accent:win.appearance.accent
        background: Rectangle {color:win.appearance.background;radius:win.appearance.radius;border.color:look.neon?look.accent:"transparent"}
        onOpened:renameTitle.forceActiveFocus()
        onAccepted:backend.renameChat(chatId,renameTitle.text)
        contentItem: TextField {id:renameTitle;objectName:"renameChatTitle";maximumLength:200;placeholderText:qsTr("Chat name")}
    }
    Dialog {
        Overlay.modal:Rectangle {color:look.neon?"#c00a0814":win.Material.backgroundDimColor}
        id:deleteDialog;implicitHeight:280;height:Math.min(win.height-40,280);objectName:"deleteChatDialog";property string chatId:"";property string chatTitle:"";focus:true;anchors.centerIn:Overlay.overlay;modal:true;width:Math.min(win.width-40,480);title:qsTr("Delete chat?");standardButtons:Dialog.Yes|Dialog.Cancel
        Material.theme:win.appearance.light?Material.Light:Material.Dark;Material.background:win.appearance.background;Material.foreground:win.appearance.foreground;Material.accent:win.appearance.accent
        background: Rectangle {color:win.appearance.background;radius:win.appearance.radius;border.color:look.neon?look.accent:"transparent"}
        onAccepted:backend.deleteChat(chatId)
        contentItem: PlainLabel {wrapMode:Text.Wrap;textFormat:Text.PlainText;text:qsTr("Delete “%1” from saved chats? This cannot be undone here. Generated files are kept separately.").arg(deleteDialog.chatTitle)}
    }
    Dialog {
        Overlay.modal:Rectangle {color:look.neon?"#c00a0814":win.Material.backgroundDimColor}
        id:projectDialog;objectName:"projectDialog";focus:true;anchors.centerIn:Overlay.overlay;modal:true;width:Math.min(win.width-40,480);title:qsTr("Choose project");standardButtons:Dialog.Save|Dialog.Cancel
        Material.theme:win.appearance.light?Material.Light:Material.Dark;Material.background:win.appearance.background;Material.foreground:win.appearance.foreground;Material.accent:win.appearance.accent
        background: Rectangle {color:win.appearance.background;radius:win.appearance.radius;border.color:look.neon?look.accent:"transparent"}
        onAccepted:backend.selectProject(projectChoice.currentIndex>0?backend.projects[projectChoice.currentIndex-1]:"")
        contentItem: ColumnLayout {
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("The selected project’s notes will be used for this chat.")}
            PlainComboBox {id:projectChoice;objectName:"projectChoice";Layout.fillWidth:true;model:[qsTr("No project")].concat(backend.projects)}
        }
    }
    Dialog {
        Overlay.modal:Rectangle {color:look.neon?"#c00a0814":win.Material.backgroundDimColor}
        id:newProjectDialog;objectName:"newProjectDialog";focus:true;anchors.centerIn:Overlay.overlay;modal:true;width:Math.min(win.width-40,480);title:qsTr("New project")
        Material.theme:win.appearance.light?Material.Light:Material.Dark;Material.background:win.appearance.background;Material.foreground:win.appearance.foreground;Material.accent:win.appearance.accent
        background:Rectangle {color:win.appearance.background;radius:win.appearance.radius;border.color:look.neon?look.accent:"transparent"}
        onOpened:newProjectName.forceActiveFocus()
        onClosed:newProjectName.clear()
        onAccepted:{if(win.publicReady)backend.createProject(newProjectName.text)}
        contentItem:ColumnLayout {
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Create public project notes and link this chat. An existing name selects that project.");textFormat:Text.PlainText}
            TextField {id:newProjectName;objectName:"newProjectName";Layout.fillWidth:true;maximumLength:60;placeholderText:qsTr("Project name")}
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Up to 60 characters: letters, numbers, spaces, underscores and . ' & ( ) -");textFormat:Text.PlainText}
        }
        footer:DialogButtonBox {
            ChipButton {appearance:win.appearance;objectName:"createProjectButton";text:qsTr("Create and link");enabled:win.publicReady && backend.validProjectName(newProjectName.text);DialogButtonBox.buttonRole:DialogButtonBox.AcceptRole}
            ChipButton {appearance:win.appearance;objectName:"cancelProjectButton";text:qsTr("Cancel");DialogButtonBox.buttonRole:DialogButtonBox.RejectRole}
            onAccepted:newProjectDialog.accept()
            onRejected:newProjectDialog.reject()
        }
    }
    Dialog {
        Overlay.modal:Rectangle {color:look.neon?"#c00a0814":win.Material.backgroundDimColor}
        id:gpuDialog;implicitHeight:280;height:Math.min(win.height-40,280);objectName:"gpuDialog";focus:true;anchors.centerIn:Overlay.overlay;modal:true;width:Math.min(win.width-40,480);title:qsTr("Use the busy graphics card?");standardButtons:Dialog.Yes|Dialog.Cancel
        Material.theme:win.appearance.light?Material.Light:Material.Dark;Material.background:win.appearance.background;Material.foreground:win.appearance.foreground;Material.accent:win.appearance.accent
        background: Rectangle {color:win.appearance.background;radius:win.appearance.radius;border.color:look.neon?look.accent:"transparent"}
        onAccepted:backend.runDespiteGpuWait()
        contentItem: PlainLabel {wrapMode:Text.Wrap;text:qsTr("The assistant can ask to run this turn now. It may slow other work or run out of memory. Other jobs will not be stopped. Cancel keeps waiting.")}
    }
    Dialog {
        Overlay.modal:Rectangle {color:look.neon?"#c00a0814":win.Material.backgroundDimColor}
        id: reportDialog; focus:true; objectName:"reportDialog"; anchors.centerIn: Overlay.overlay; modal: true; width: Math.min(win.width-40,800); height: Math.min(win.height-40,650); title: qsTr("Task report"); standardButtons: Dialog.Close
        Material.theme: win.appearance.light ? Material.Light : Material.Dark
        Material.foreground: win.appearance.foreground
        Material.background: win.appearance.background
        Material.accent: win.appearance.accent
        background: Rectangle {color:win.appearance.background;radius:win.appearance.radius;border.color:look.neon?look.accent:"transparent"}
        ColumnLayout {
            anchors.fill: parent
            ChipButton {appearance:win.appearance;objectName:"openOutputFolder";text:qsTr("Open output folder");visible:backend.hasOutputFolder;enabled:!backend.taskBusy;onClicked:backend.openOutputFolder();Material.roundedScale:win.appearance.radius}
            PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:backend.taskStatus;textFormat:Text.PlainText;visible:backend.report.length>0}
            ScrollView {Layout.fillWidth:true;Layout.fillHeight:true;TextArea {objectName:"taskReportText";readOnly:true;selectByMouse:true;wrapMode:TextEdit.Wrap;textFormat:TextEdit.PlainText;text:backend.report || backend.taskStatus}}
        }
    }
    Dialog {
        Overlay.modal:Rectangle {color:look.neon?"#c00a0814":win.Material.backgroundDimColor}
        id: help; implicitHeight:360; height:Math.min(win.height-40,360); objectName: "help"; anchors.centerIn: Overlay.overlay; modal: true; title: qsTr("Stinger shortcuts"); standardButtons: Dialog.Close; width: Math.min(win.width - 40, 460)
        contentItem: PlainLabel { objectName:"shortcutHelpText"; wrapMode: Text.Wrap; text: qsTr("Enter or Ctrl+Enter: send\nShift+Enter: new line\nCtrl+Q: close\nF1: help\n\nClosing this window does not stop your assistant. Use Stop and wait for Ready.") + (win.hasFeature("attachments") ? qsTr("\nAttach uses public chat only.") : "") + (win.hasFeature("dictation") ? qsTr("\nDictate uses public chat only. Dictation is reviewed before sending.") : "") + (win.hasFeature("private") && win.privateController.enabled ? qsTr("\nOpen Private for the separate locked conversation.") : "") }
    }
}
