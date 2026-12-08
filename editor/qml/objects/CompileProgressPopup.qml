import "../themes/fluent/Colors.js" as Colors
import "../themes/tibia" as TibiaSkin
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../style"

/** Blocking progress window shown while the client files are compiled or exported. */
Popup {
    id: compilePopup
    property var backend
    property var owner
    objectName: "compileProgressPopup"
    parent: owner.contentItem
    anchors.centerIn: parent
    width: 400
    padding: 16
    modal: true
    closePolicy: Popup.NoAutoClose
    visible: backend.compiling
    background: DmeDialogBackground {}
    ColumnLayout {
        width: parent.width
        spacing: 10
        Label {
            text: compilePopup.backend.compileStage.startsWith("Import:") ? "Importing objects"
                : compilePopup.backend.compileStage.startsWith("Converting") ? "Converting project"
                : compilePopup.backend.compileStage.startsWith("Creating OTB items") ? "Creating OTB items"
                : compilePopup.backend.compileStage.startsWith("Exporting") ? "Exporting selected objects"
                : compilePopup.backend.compileStage === "Optimizing sprites" ? "Optimizing sprites" : "Compiling client"
            font.bold: true
            color: Colors.c("heading")
        }
        Label {
            Layout.fillWidth: true
            text: compilePopup.backend.compileStage
            color: Colors.c("muted")
            elide: Text.ElideRight
        }
        Rectangle {
            objectName: "compileProgressBar"
            Layout.fillWidth: true
            height: 14
            color: Colors.c("field")
            border.color: Colors.c("border")
            TibiaSkin.TibiaSkin { anchors.fill: parent; kind: "field" }
            Rectangle {
                x: 2
                y: 2
                height: parent.height - 4
                width: Math.max(0, (parent.width - 4) * Math.min(100, compilePopup.backend.compileProgress) / 100)
                color: Colors.c("accent")
            }
        }
        Label {
            Layout.alignment: Qt.AlignRight
            text: compilePopup.backend.compileProgress + "%"
            color: Colors.c("muted")
        }
    }
}
