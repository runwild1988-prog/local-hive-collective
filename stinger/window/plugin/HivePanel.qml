import QtQuick
import QtQuick.Controls
import "LocalStinger"
Item {
    id: panel
    readonly property string windowSubtitle:connection.releaseBuild?qsTr("Local AI conversations"):connection.personalService?qsTr("Local conversation · Private is not enabled"):qsTr("Local test chat and tasks · your personal assistant stays separate")
    PrivateConnection {id:privateConnection}
    StingerConnection { id: connection; objectName:"stingerConnection" }
    StingerPalette { id: colors }
    StingerView { id:view; embedded:true; anchors.fill: parent; backend:connection;theme:colors;privateController:privateConnection }
    Connections {target:panel.Window.window;function onClosing(event){if(!connection.releaseBuild && (privateConnection.unlocked || privateConnection.working)){event.accepted=false;privateConnection.lock();return}if(view.hasDraft){event.accepted=false;discard.open()}}}
    Dialog {id:discard;objectName:"discardDraftsDialog";parent:Overlay.overlay;anchors.centerIn:parent;modal:true;title:qsTr("Discard unsaved changes?");standardButtons:Dialog.Discard|Dialog.Cancel;onDiscarded:{view.clearDrafts();panel.Window.window.close()}}
    function refresh(){
        if(!connection.releaseBuild){connection.refreshTasks();return}
        if(!connection.connected)connection.reconnect()
        else {connection.controls.refreshModels();connection.catalog.refresh()}
    }
    Component.onCompleted: connection.reconnect()
}
