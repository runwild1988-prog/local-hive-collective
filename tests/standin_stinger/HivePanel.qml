// A stand-in for the Stinger page, for Hive's own tests: what Hive expects of the real one and nothing else.
import QtQuick
Item {
    objectName:"standinStinger"
    readonly property string windowSubtitle:"Stand-in chat"
    property int refreshed:0
    function refresh(){refreshed++}
    Text {anchors.centerIn:parent;color:"white";text:"Stand-in Stinger page"}
}
