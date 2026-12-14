import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A raised, softly lit surface; still a native accessible keyboard button.
Button {
    id:control
    required property var appearance
    property bool reducedMotion:false
    property bool compact:false
    property bool releaseGlow:false
    readonly property real lightLevel:!enabled?0:down?1:checked?.7:releaseGlow?.8:hovered||visualFocus?.5:.12
    implicitHeight:compact?32:44
    implicitWidth:Math.max(76,implicitContentWidth+28)
    leftPadding:12;rightPadding:12;topPadding:4;bottomPadding:7
    topInset:0;bottomInset:0;leftInset:0;rightInset:0
    hoverEnabled:true
    onReleased:{releaseGlow=true;afterPress.restart()}
    onCanceled:releaseGlow=false
    Timer {id:afterPress;interval:240;onTriggered:control.releaseGlow=false}
    background:Item {
        opacity:control.enabled?1:.4
        Rectangle {x:2;y:5;width:parent.width-4;height:parent.height-5;radius:14;color:control.appearance.light?"#a4b0be":"#03060b"}
        Rectangle {
            id:surface;x:1;y:control.down?3:0;width:parent.width-2;height:parent.height-5;radius:14
            Behavior on y {enabled:!control.reducedMotion;NumberAnimation {duration:80}}
            gradient:Gradient {
                GradientStop {position:0;color:control.appearance.light?"#ffffff":"#2b3547"}
                GradientStop {position:1;color:control.appearance.light?"#e0e7ef":"#151b28"}
            }
            border.width:control.visualFocus?2:1
            border.color:Qt.rgba(control.appearance.accent.r,control.appearance.accent.g,control.appearance.accent.b,.25+control.lightLevel*.65)
            Rectangle {
                anchors.fill:parent;anchors.margins:1;radius:13;color:control.appearance.accent
                opacity:control.lightLevel*(control.appearance.light?.16:.14)
                Behavior on opacity {enabled:!control.reducedMotion;NumberAnimation {duration:120}}
            }
            Rectangle {anchors.left:parent.left;anchors.right:parent.right;anchors.top:parent.top;anchors.leftMargin:11;anchors.rightMargin:11;anchors.topMargin:3;height:1;color:control.appearance.foreground;opacity:.1+control.lightLevel*.15}
            Rectangle {anchors.horizontalCenter:parent.horizontalCenter;anchors.bottom:parent.bottom;anchors.bottomMargin:3;width:parent.width*.28;height:2;radius:1;color:control.appearance.accent;opacity:control.lightLevel
                Behavior on opacity {enabled:!control.reducedMotion;NumberAnimation {duration:120}}
            }
        }
    }
    contentItem:PlainText {
        text:control.text;font:control.font;color:control.appearance.foreground;opacity:control.enabled?1:.5
        elide:Text.ElideRight;horizontalAlignment:Text.AlignHCenter;verticalAlignment:Text.AlignVCenter
        transform:Translate {y:control.down?2:0;Behavior on y {enabled:!control.reducedMotion;NumberAnimation {duration:80}}}
    }
}
