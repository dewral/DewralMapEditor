import "../themes/fluent/Colors.js" as Colors
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import "../style"

/** Exports the selected objects as images or Object Builder OBD files. */
DmeDialog {
    id: objectExportDialog
    property var backend
    property var owner
    property string format: "png"
    property bool transparent: true
    property string exportError: ""
    readonly property bool obdAvailable: Number(String(backend.info.spriteDimension || "32x32").split("x")[0]) === 32
    objectName: "objectExportDialog"
    title: "Export"
    width: 420
    onOpened: {
        const categories = ["item", "outfit", "effect", "missile"];
        exportName.text = categories[backend.category];
        const preferences = backend.preferences();
        exportFolder.text = preferences.exportFolder;
        format = ["png", "bmp", "jpg"].includes(preferences.exportFormat) ? preferences.exportFormat : "png";
        transparent = Boolean(preferences.transparentBackground);
        exportError = "";
    }
    contentItem: ColumnLayout {
        spacing: 8
        Label {
            text: "Name"
            color: Colors.c("muted")
        }
        DmeTextField {
            id: exportName
            objectName: "exportNameField"
            Layout.fillWidth: true
        }
        Label {
            text: "Output folder"
            color: Colors.c("muted")
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            DmeTextField {
                id: exportFolder
                objectName: "exportFolderField"
                Layout.fillWidth: true
            }
            DmeButton {
                text: "Browse…"
                onClicked: objectExportFolderDialog.open()
            }
        }
        Label {
            text: "Format"
            color: Colors.c("muted")
        }
        RowLayout {
            spacing: 4
            Repeater {
                model: [["PNG", "png", "exportPngFormat"], ["BMP", "bmp", "exportBmpFormat"], ["JPG", "jpg", "exportJpgFormat"], ["OBD", "obd", "exportObdFormat"]]
                DmeButton {
                    required property var modelData
                    objectName: modelData[2]
                    text: modelData[0]
                    checked: objectExportDialog.format === modelData[1]
                    enabled: modelData[1] !== "obd" || objectExportDialog.obdAvailable
                    onClicked: objectExportDialog.format = modelData[1]
                }
            }
        }
        DmeCheckBox {
            objectName: "transparentExportToggle"
            text: "Transparent background"
            enabled: objectExportDialog.format === "png"
            opacity: enabled ? 1 : 0.45
            checked: objectExportDialog.transparent
            onClicked: objectExportDialog.transparent = !checked
        }
        Label {
            text: objectExportDialog.exportError
            visible: text.length > 0
            color: "#e06c6c"
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 8
            spacing: 8
            Item {
                Layout.fillWidth: true
            }
            DmeButton {
                objectName: "confirmObjectExport"
                text: "Export"
                variant: "primary"
                onClicked: {
                    const count = objectExportDialog.backend.exportObjects(exportFolder.text, exportName.text, objectExportDialog.format, objectExportDialog.transparent);
                    if (count > 0)
                        objectExportDialog.close();
                    else
                        objectExportDialog.exportError = objectExportDialog.backend.status;
                }
            }
            DmeButton {
                text: "Cancel"
                onClicked: objectExportDialog.close()
            }
        }
    }
    FolderDialog {
        id: objectExportFolderDialog
        title: "Choose output folder"
        onAccepted: exportFolder.text = objectExportDialog.backend.localPath(selectedFolder.toString())
    }
}
