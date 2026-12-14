import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
StingerDialog {
    id:root
    property bool personalService:false
    palette.window:theme.background
    palette.windowText:theme.foreground
    palette.text:theme.foreground
    palette.base:theme.background
    palette.button:theme.background
    palette.buttonText:theme.foreground
    palette.highlight:theme.accent
    palette.highlightedText:theme.accentForeground
    required property var app
    title:qsTr("Saved pages")
    function displayDate(value) {
        if (!value) return ""
        let date = new Date(value)
        return isNaN(date.getTime()) ? qsTr("Date unavailable") : date.toLocaleDateString(Qt.locale(), "d MMM yyyy") + " · " + date.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
    }
    onOpened:app.loadPages()
    Connections {target:root.app
        function onReset(){root.close()}
        function onPagesLoaded(){pages.currentIndex=-1}
        function onPageLoaded(){versions.currentIndex=-1;compareVersion.currentIndex=-1}
        function onPageTextLoaded(){compareVersion.currentIndex=-1}
    }
    contentItem:ColumnLayout {
        LayoutMirroring.enabled:root.rightToLeft;LayoutMirroring.childrenInherit:true
        PlainLabel {visible:root.app.comparedVersion===0;Layout.fillWidth:true;wrapMode:Text.Wrap;text:qsTr("Pages from public chats. Every saved version remains available.")}
        PlainComboBox {id:pages;objectName:"savedPageChoice";Layout.fillWidth:true;model:root.app.pages;textRole:"title";displayText:currentIndex<0?qsTr("Choose a saved page"):currentText;enabled:!root.app.working;onActivated:root.app.loadPage(root.app.pages[currentIndex].id)}
        PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;visible:root.app.pages.length===0&&!root.app.working;text:qsTr("No saved pages loaded. Ask your assistant to create a page, or refresh to try again.")}
        PlainComboBox {id:versions;objectName:"savedVersionChoice";Layout.fillWidth:true;model:root.app.page.versions||[];textRole:"v";displayText:currentIndex<0?qsTr("Choose a version"):qsTr("Version %1").arg(currentText);enabled:!root.app.working;onActivated:root.app.loadPageVersion(model[currentIndex].v)}
        PlainLabel {objectName:"savedVersionDetails";visible:root.app.comparedVersion===0;Layout.fillWidth:true;wrapMode:Text.Wrap;maximumLineCount:2;elide:Text.ElideRight;text:versions.currentIndex>=0?root.displayDate(versions.model[versions.currentIndex].created)+"\n"+String(versions.model[versions.currentIndex].note||""):"";textFormat:Text.PlainText}
        RowLayout {Layout.fillWidth:true
            PlainComboBox {id:compareVersion;objectName:"compareVersionChoice";Layout.fillWidth:true;model:root.app.page.versions||[];textRole:"v";displayText:currentIndex<0?qsTr("Compare with version…"):qsTr("Version %1").arg(currentText);enabled:!root.app.working&&root.app.pageVersion>0;onActivated:root.app.clearComparison()}
            ChipButton {appearance:root.theme;objectName:"comparePageVersions";text:qsTr("Compare");enabled:root.app.available&&!root.app.working&&root.app.pageVersion>0&&compareVersion.currentIndex>=0&&Number(compareVersion.currentText)!==root.app.pageVersion;onClicked:root.app.comparePageVersion(Number(compareVersion.currentText))}
        }
        PlainLabel {Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.app.comparedVersion>0?qsTr("Text changes (read-only). − removed, + added. Page layout is not compared."):qsTr("Saved text (read-only). Open in browser to view the page’s layout.")}

        // The layout supplies height; intrinsic height must not depend on the viewport-backed contentHeight.
        ScrollView {id:pageScroll;objectName:"savedPageScroll";Layout.fillWidth:true;Layout.fillHeight:true;Layout.minimumHeight:0;implicitHeight:0
            contentWidth:availableWidth
            contentHeight:Math.max(availableHeight,pageText.contentHeight+pageText.topPadding+pageText.bottomPadding)
            ScrollBar.vertical.objectName:"savedPageScrollBar"
            ScrollBar.vertical.policy:contentHeight>availableHeight+1?ScrollBar.AlwaysOn:ScrollBar.AlwaysOff
            ScrollBar.horizontal.policy:ScrollBar.AlwaysOff
            TextArea {id:pageText;objectName:"savedPageText";topInset:0;bottomInset:0;topPadding:12;bottomPadding:12;readOnly:true;selectByMouse:true;wrapMode:TextEdit.Wrap;textFormat:TextEdit.PlainText;text:root.app.comparedVersion>0?root.app.pageComparison:root.app.pageText;Accessible.name:qsTr("Saved page contents")}
        }
        PlainLabel {objectName:"pagesStatus";Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.app.status;textFormat:Text.PlainText}
        Flow {Layout.fillWidth:true;spacing:8
            ChipButton {appearance:root.theme;objectName:"showPageSource";text:qsTr("Show version text");visible:root.app.comparedVersion>0;onClicked:root.app.clearComparison()}
            ChipButton {appearance:root.theme;objectName:"openSavedPage";text:qsTr("Open selected version");enabled:root.app.available&&!root.app.working&&root.app.pageVersion>0;onClicked:root.app.openPageVersion()}
            ChipButton {appearance:root.theme;objectName:"refreshSavedPages";text:qsTr("Refresh");enabled:root.app.available&&!root.app.working;onClicked:root.app.loadPages()}
            ChipButton {appearance:root.theme;objectName:"closeSavedPages";text:qsTr("Close");onClicked:root.close()}
        }
    }
}
