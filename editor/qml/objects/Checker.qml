import "../themes/fluent/Colors.js" as Colors
import "../themes/tibia" as TibiaSkin
import QtQuick
import Tibia 1.0

/** Transparency checkerboard behind sprite previews, in theme colors. */
Rectangle {
    id: root
    readonly property string style: Backend.uiTheme.style
    color: Colors.c("base")
    clip: true
    onStyleChanged: checker.requestPaint()
    Canvas {
        id: checker
        anchors.fill: parent
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d");
            ctx.fillStyle = Colors.c("base");
            ctx.fillRect(0, 0, width, height);
            ctx.fillStyle = Colors.c("cell");
            for (let y = 0; y < height; y += 12)
                for (let x = 0; x < width; x += 12)
                    if ((x / 12 + y / 12) % 2 === 0)
                        ctx.fillRect(x, y, 12, 12);
        }
    }
    Rectangle {
        anchors.fill: parent
        color: "transparent"
        border.color: Colors.c("cellBorder")
        visible: !Colors.isTibia()
    }
    TibiaSkin.TibiaSkin {
        anchors.fill: parent
        frameOnly: true
    }
}
