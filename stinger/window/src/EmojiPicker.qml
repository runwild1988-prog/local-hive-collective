import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
StingerDialog {
    id:root
    title:qsTr("Emoji")
    width:Math.min(parent.width-24,420);height:Math.min(parent.height-24,480)
    signal chosen(string emoji)
    readonly property var choices:[
        ["😀",qsTr("Grinning face")],["😊",qsTr("Smiling face")],["😂",qsTr("Laughing")],["🥰",qsTr("Love")],
        ["😎",qsTr("Cool")],["🤔",qsTr("Thinking")],["😮",qsTr("Surprised")],["😢",qsTr("Sad")],
        ["👍",qsTr("Thumbs up")],["👎",qsTr("Thumbs down")],["👏",qsTr("Applause")],["🙌",qsTr("Celebration")],
        ["❤️",qsTr("Heart")],["💜",qsTr("Purple heart")],["✨",qsTr("Sparkles")],["🎉",qsTr("Party")],
        ["🐝",qsTr("Insect")],["🌻",qsTr("Sunflower")],["☀️",qsTr("Sun")],["🌙",qsTr("Moon")],
        ["✅",qsTr("Check mark")],["❓",qsTr("Question")],["💡",qsTr("Idea")],["🚀",qsTr("Rocket")]
    ]
    contentItem:ColumnLayout {
        LayoutMirroring.enabled:root.rightToLeft;LayoutMirroring.childrenInherit:true
        PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Insert into your message. Nothing is sent.")}
        ScrollView {Layout.fillWidth:true;Layout.fillHeight:true
            GridView {id:grid;objectName:"emojiGrid";clip:true;cellWidth:Math.floor(width/4);cellHeight:48;model:root.choices
                delegate:ToolButton {
                    required property var modelData
                    required property int index
                    objectName:"emojiChoice"+index;width:grid.cellWidth;height:grid.cellHeight;text:modelData[0];font.pixelSize:26
                    Accessible.name:modelData[1];ToolTip.text:modelData[1];ToolTip.visible:hovered||activeFocus
                    onClicked:{root.chosen(modelData[0]);root.close()}
                }
            }
        }
        ChipButton {appearance:root.theme;objectName:"closeEmojiPicker";text:qsTr("Close");onClicked:root.close()}
    }
}
