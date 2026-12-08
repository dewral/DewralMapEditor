import "../themes/fluent/Colors.js" as Colors
import QtQuick
import QtQuick.Controls
Button {
    id: root
    property string tip: ""
    property bool accent: false
    implicitWidth: Math.max(32, contentItem.implicitWidth + 22)
    implicitHeight: 32
    hoverEnabled: true
    padding: 7
    font.pixelSize: 12
    background: Rectangle {
        radius: 4
        color: root.accent ? (root.down ? "#2787cb" : Colors.c("accent"))
                          : root.checked ? (root.hovered ? Colors.c("selectedHover") : Colors.c("selected"))
                          : root.down ? Colors.c("pressed") : root.hovered ? Colors.c("hover") : Colors.c("button")
        border.color: root.accent ? "transparent" : Colors.c("border")
        opacity: root.enabled ? 1 : 0.4
        Rectangle {
            visible: root.checked && !root.accent
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width - 12
            height: 3
            radius: 1.5
            color: Colors.c("accent")
        }
    }
    contentItem: Text {
        text: root.text
        font: root.font
        color: root.enabled ? (root.accent ? "#101b23" : Colors.c("text")) : Colors.c("disabled")
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
    ToolTip.visible: hovered && tip.length > 0
    ToolTip.text: tip
    ToolTip.delay: 650
}
