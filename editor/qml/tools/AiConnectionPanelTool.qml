import QtQuick
import Tibia 1.0
import "../components"

AiConnectionPanel {
    required property var environment
    parent: environment.aiPanelHost
    anchors.fill: parent
    onClosed: environment.aiPanelHost.close()
    onSetupRequested: environment.aiConnectDialog.open()
    onApplyFailed: message => environment.app.showToast(message)
}
