import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Presentation only. The runtime adapter supplies verified, mode-scoped entries.
// This component deliberately has no networking or tool-execution actions.
Dialog {
    Overlay.modal:Rectangle {color:root.theme.neon===true?"#c00a0814":root.Material.backgroundDimColor}
    implicitWidth:680;implicitHeight:720
    id: root
    required property var theme
    property bool rightToLeft: false
    property string catalogState: "unavailable" // unavailable, loading, error, ready
    property string statusText: ""
    property string scopeText: ""
    property var entries: [] // name, kind, description, availability, reason
    signal refreshRequested()
    objectName: "capabilityDialog"
    title: qsTr("Tools & Skills")
    focus: true
    modal: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(parent.width - 24, 680)
    height: Math.min(parent.height - 24, 720)
    standardButtons: Dialog.Close
    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.foreground: theme.foreground
    Material.background: theme.background
    Material.accent: theme.accent
    background: Rectangle {
        color: root.theme.background
        radius: root.theme.radius
        border.color: root.theme.neon===true?root.theme.accent:root.theme.foreground
    }
    header: PlainLabel {
        text:root.title;textFormat:Text.PlainText;font.pixelSize:24
        leftPadding:24;rightPadding:24;topPadding:20;bottomPadding:12
        color:root.theme.foreground;wrapMode:Text.Wrap
    }
    footer: DialogButtonBox {
        background:Item {}
        standardButtons: Dialog.Close
        LayoutMirroring.enabled: root.rightToLeft
        LayoutMirroring.childrenInherit: true
    }
    contentItem: ColumnLayout {
        LayoutMirroring.enabled: root.rightToLeft
        LayoutMirroring.childrenInherit: true
        PlainLabel {
            Layout.fillWidth: true
            text: qsTr("Tools perform actions. Skills give your assistant instructions for using them.")
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            horizontalAlignment: Text.AlignLeft
        }
        PlainLabel {
            objectName: "capabilityScope"
            Layout.fillWidth: true
            visible: root.catalogState === "ready" && text.length > 0
            text: root.catalogState === "ready" ? root.scopeText : ""
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            horizontalAlignment: Text.AlignLeft
            font.bold: true
        }
        PlainLabel {
            objectName: "capabilityStatus"
            Layout.fillWidth: true
            text: root.catalogState === "loading" ? qsTr("Checking available tools and skills…")
                : root.catalogState === "ready" ? root.statusText
                : root.catalogState === "error" ? (root.statusText || qsTr("Could not check tools and skills. Refresh to try again."))
                : qsTr("Tools and skills information is unavailable for this connection.")
            visible: text.length > 0
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            horizontalAlignment: Text.AlignLeft
        }
        PlainLabel {
            Layout.fillWidth: true
            visible: root.catalogState === "ready" && root.entries.length === 0
            text: qsTr("No tools or skills were reported for this mode.")
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            horizontalAlignment: Text.AlignLeft
        }
        ListView {
            id: list
            objectName: "capabilityList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 4
            // Remove old rows immediately whenever the current facts are unknown.
            model: root.catalogState === "ready" ? root.entries : []
            ScrollBar.vertical: ScrollBar {}
            delegate: Column {
                id: row
                required property var modelData
                width: ListView.view.width - 16
                spacing: 4
                PlainLabel {
                    width:parent.width;visible:text.length>0
                    text:row.modelData.heading || "";textFormat:Text.PlainText
                    font.bold:true;topPadding:12;bottomPadding:6
                }
                ItemDelegate {
                    id:entry;objectName:"capabilityEntry";width:parent.width
                    property bool expanded:false
                    onClicked:expanded=!expanded
                    contentItem:PlainLabel {
                        objectName:"capabilityName";text:row.modelData.name || ""
                        textFormat:Text.PlainText;elide:Text.ElideRight
                        color:root.theme.foreground
                    }
                    PlainToolTip {visible:parent.hovered; text:(row.modelData.name || "") + " — " + (row.modelData.description || "") + " " + (row.modelData.reason || "")}
                    Accessible.description:(row.modelData.description || "") + " " + (row.modelData.reason || "")
                }
                PlainLabel {
                    objectName:"capabilityAvailability";width:parent.width
                    visible:entry.expanded || row.modelData.availability!=="available"
                    text:row.modelData.availability==="unavailable"?qsTr("Unavailable: %1").arg(row.modelData.reason || "")
                        :row.modelData.availability!=="available"?qsTr("Not checked")
                        :(row.modelData.description || "") + " " + (row.modelData.reason || "")
                    wrapMode:Text.Wrap;textFormat:Text.PlainText
                }

            }
        }
        ChipButton {appearance:root.theme;
            objectName: "refreshCapabilities"
            text: qsTr("Refresh")
            enabled: root.catalogState !== "loading"
            onClicked: root.refreshRequested()
        }
    }
}
