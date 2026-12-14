import QtQuick

// Hive-like terminal palette; Joker preserves the vivid Stinger variant.
QtObject {
    required property var base
    property bool neon: true
    readonly property bool light: base.light
    readonly property int radius: base.radius
    readonly property color background: neon ? (light ? "#f5f1fa" : "#13111c") : (light ? "#f5f7fb" : "#0d1018")
    readonly property color foreground: neon ? (light ? "#281d34" : "#f5f0fa") : (light ? "#172238" : "#e1e8f5")
    readonly property color accent: neon ? (light ? "#693194" : "#c77dff") : (light ? "#176b78" : "#66e3ed")
    readonly property color accentForeground: neon ? (light ? "#ffffff" : "#21102f") : (light ? "#ffffff" : "#0d1018")
    readonly property color signal: neon ? (light ? "#426b16" : "#3fbf7f") : (light ? "#176b78" : "#66e3ed")
    readonly property color trim: light ? "#ab2145" : "#e0264a"
    readonly property color signalForeground: neon ? (light ? "#ffffff" : "#172307") : (light ? "#ffffff" : "#0d1018")
    readonly property var colors: neon ? Object.assign({}, base.colors, {
        lighter_background: light ? "#fffbff" : "#28192f",
        selection: light ? "#d6c3e8" : "#3a1f4a",
        muted: light ? "#655471" : "#b6a8c6",
        red: light ? "#ab2145" : "#ff95aa",
        yellow: light ? "#825a05" : "#e0b040"
    }) : Object.assign({},base.colors,{
        lighter_background:light?"#ffffff":"#151b29",
        selection:light?"#ccd5e3":"#303b51",
        muted:light?"#56647a":"#9aaac3",
        red:light?"#ae2444":"#ff95aa",
        yellow:light?"#825a05":"#b5e78b"
    })
}
