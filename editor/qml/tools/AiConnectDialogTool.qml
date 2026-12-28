import QtQuick
import Tibia 1.0
import "../dialogs"

AiConnectDialog {
    required property var environment
    onClosed: Qt.callLater(() => environment.aiConnectLoader.active = false)
}
