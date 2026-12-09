import "../themes/fluent/Colors.js" as Colors
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "../style"

/** Paints the pixels of one sprite cell of the selected object. */
DmeDialog {
    id: pixelEditor
    property var backend
    property color paintColor: "#ffffff"
    property bool erase: false
    title: backend.pixelEditSpriteId > 0 ? "Edit sprite " + backend.pixelEditSpriteId : "Paint new sprite"
    width: 590
    height: 670
    closePolicy: Popup.NoAutoClose
    function paintAt(x, y) {
        const size = backend.pixelEditSize;
        if (size < 1)
            return;
        backend.paintPixel(Math.floor(x / pixelImage.width * size), Math.floor(y / pixelImage.height * size), erase ? Qt.rgba(0, 0, 0, 0) : paintColor);
    }
    function finish(save) {
        if (save)
            backend.savePixelEdit();
        else
            backend.cancelPixelEdit();
        close();
    }
    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            spacing: 8
            DmeButton {
                text: "Color…"
                onClicked: colorPicker.open()
            }
            Rectangle {
                implicitWidth: 28
                implicitHeight: 22
                color: pixelEditor.paintColor
                border.color: Colors.c("border")
            }
            DmeCheckBox {
                text: "Eraser"
                checked: pixelEditor.erase
                onClicked: pixelEditor.erase = !checked
            }
            Item {
                Layout.fillWidth: true
            }
            DmeButton {
                text: "Reset pixels"
                onClicked: pixelEditor.backend.resetPixelEdit()
            }
        }
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Checker {
                anchors.centerIn: parent
                width: pixelImage.width
                height: pixelImage.height
            }
            Image {
                id: pixelImage
                anchors.centerIn: parent
                width: Math.min(500, pixelEditor.backend.pixelEditSize * 12)
                height: width
                source: pixelEditor.backend.pixelEditActive ? "image://itempreview/pixel-editor?v=" + pixelEditor.backend.pixelEditRevision : ""
                cache: false
                smooth: false
                fillMode: Image.Stretch
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.CrossCursor
                    onPressed: mouse => pixelEditor.paintAt(mouse.x, mouse.y)
                    onPositionChanged: mouse => {
                        if (mouse.buttons & Qt.LeftButton)
                            pixelEditor.paintAt(mouse.x, mouse.y);
                    }
                }
            }
        }
        Label {
            text: pixelEditor.backend.pixelEditSpriteId > 0 ? "Editing this sprite also changes other objects that reference its ID." : "Saving adds a new sprite and assigns it to this cell."
            color: Colors.c("muted")
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item {
                Layout.fillWidth: true
            }
            DmeButton {
                text: "Save"
                variant: "primary"
                onClicked: pixelEditor.finish(true)
            }
            DmeButton {
                text: "Cancel"
                onClicked: pixelEditor.finish(false)
            }
        }
    }
    ColorDialog {
        id: colorPicker
        title: "Paint color"
        selectedColor: pixelEditor.paintColor
        onAccepted: pixelEditor.paintColor = selectedColor
    }
}
