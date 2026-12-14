import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
ApplicationWindow {
    id: window
    width: 1000; height: 760; minimumWidth: 620; minimumHeight: 560
    visible: true; title: backendBridge.catalog.assistantName+" · "+qsTr("Stinger Interface")
    font.family:"JetBrains Mono"
    color: theme.background
    Material.theme: theme.light ? Material.Light : Material.Dark
    StingerView { id: view; anchors.fill: parent; backend: backendBridge; theme: paletteBridge; privateController:privateBridge; onCloseRequested: window.close() }
    onClosing: function(event) { if(privateBridge.unlocked || privateBridge.working){privateBridge.lock();event.accepted=false;return;} if(view.hasDraft){ event.accepted=false; discard.open() } }
    Dialog { id: discard; objectName:"discardDraftsDialog"; anchors.centerIn: Overlay.overlay; modal:true; title:qsTr("Discard unsaved changes?");standardButtons:Dialog.Discard|Dialog.Cancel;onDiscarded:{view.clearDrafts();window.close()} }
}
