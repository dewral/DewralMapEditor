import QtQuick
import QtTest
import Tibia 1.0
import "../../editor/qml/components"
import "../../editor/qml/dialogs"

Item {
    id: scene
    width: 1000
    height: 780

    QtObject {
        id: map
        property int floor: 7
        property int tileSize: 32
        signal contentUpdated()
        function renderOriginX() { return 100; }
        function renderOriginY() { return 200; }
    }
    AiProposalOverlay {
        id: overlay
        width: 640
        height: 500
        mapView: map
    }
    AiConnectionPanel {
        id: panel
        x: 660
        width: 320
        height: 700
    }
    // The editor hosts lazily loaded dialogs in an item without a size.
    Item { AiConnectDialog { id: dialog } }
    SignalSpy { id: setupSpy; target: panel; signalName: "setupRequested" }
    SignalSpy { id: closedSpy; target: panel; signalName: "closed" }
    SignalSpy { id: failedSpy; target: overlay; signalName: "applyFailed" }

    TestCase {
        name: "AiConnection"
        when: windowShown
        readonly property var ai: Backend.aiConnection
        readonly property var waitingProposal: ({
            summary: "Small cave", tiles: 40, x: 101, y: 201, width: 8, height: 5, floors: [7],
            skippedOutside: 3, skippedProtected: 0
        })

        function locate(name) {
            const item = findChild(scene, name) || findChild(dialog, name) || findChild(dialog.contentItem, name);
            verify(item, name);
            return item;
        }
        function init() {
            ai.enabled = false;
            ai.connected = false;
            ai.mode = "ask";
            ai.selectionOnly = true;
            ai.allFloors = true;
            ai.editArea = {};
            ai.proposal = {};
            ai.calls = [];
            ai.applyError = "";
            setupSpy.clear();
            closedSpy.clear();
            failedSpy.clear();
            Backend.uiTheme.style = "fluent-dark";
        }
        function cleanup() { dialog.close(); }

        function test_statusFollowsConnection() {
            compare(locate("aiConnectionStatus").text, "Off");
            mouseClick(locate("aiConnectionToggle"));
            compare(setupSpy.count, 1);
            ai.enabled = true;
            compare(locate("aiConnectionStatus").text, "On. Waiting for an AI app.");
            ai.clientName = "Claude Code";
            ai.connected = true;
            compare(locate("aiConnectionStatus").text, "Claude Code connected");
            mouseClick(locate("aiConnectionToggle"));
            compare(ai.enabled, false);
        }
        function test_permissions() {
            mouseClick(locate("aiMode-auto"));
            compare(ai.mode, "auto");
            mouseClick(locate("aiAllFloors"));
            compare(ai.allFloors, false);
            mouseClick(locate("aiSelectionOnly"));
            compare(ai.selectionOnly, false);
            verify(!locate("aiEditArea").visible);
            verify(!locate("aiAllFloors").visible);
            mouseClick(locate("aiMode-read"));
            verify(!locate("aiSelectionOnly").enabled);
        }
        function test_editArea() {
            verify(locate("aiEditArea").text.startsWith("Nothing is selected"));
            ai.editArea = { x: 1, y: 2, z: 7, width: 5, height: 4, tiles: 20 };
            compare(locate("aiEditArea").text, "Selected: 5 × 4 tiles, every floor.");
            ai.allFloors = false;
            ai.editArea = { x: 1, y: 2, z: 7, width: 5, height: 4, tiles: 11 };
            compare(locate("aiEditArea").text, "Selected: 11 tiles, floor 7.");
        }
        function test_proposalButtons_data() {
            return [
                { tag: "bar apply", button: "aiProposalApply", call: "apply" },
                { tag: "bar reject", button: "aiProposalReject", call: "reject" },
                { tag: "panel apply", button: "aiPanelApply", call: "apply" },
                { tag: "panel reject", button: "aiPanelReject", call: "reject" }
            ];
        }
        function test_proposalButtons(data) {
            verify(!locate("aiProposalBar").visible);
            ai.proposal = waitingProposal;
            verify(locate("aiProposalBar").visible);
            compare(locate("aiProposalSummary").text, "Small cave");
            waitForRendering(panel);
            mouseClick(locate(data.button));
            compare(ai.calls, [data.call]);
            verify(!locate("aiProposalBar").visible);
        }
        function test_beforeAfter() {
            ai.proposal = waitingProposal;
            ai.proposalShown = true;
            mouseClick(locate("aiProposalCompare"));
            compare(ai.proposalShown, false);
            compare(locate("aiProposalCompare").text, "Show after");
        }
        function test_applyErrorIsReported() {
            ai.applyError = "The map changed.";
            ai.proposal = waitingProposal;
            mouseClick(locate("aiProposalApply"));
            compare(failedSpy.count, 1);
            compare(failedSpy.signalArguments[0][0], "The map changed.");
        }
        function test_barFitsNarrowMap_data() {
            return [{ tag: "stacked", mapWidth: 300 }, { tag: "smallest", mapWidth: 220 }];
        }
        function test_barFitsNarrowMap(data) {
            ai.proposal = waitingProposal;
            overlay.width = data.mapWidth;
            waitForRendering(overlay);
            const bar = locate("aiProposalBar");
            verify(bar.x >= 0 && bar.x + bar.width <= data.mapWidth);
            for (const name of ["aiProposalCompare", "aiProposalReject", "aiProposalApply"]) {
                const button = locate(name),
                    corner = button.mapToItem(bar, button.width, button.height);
                verify(corner.x <= bar.width && corner.y <= bar.height, name);
            }
            overlay.width = 640;
        }
        function test_escapeClosesPanel() {
            panel.forceActiveFocus();
            keyClick(Qt.Key_Escape);
            compare(closedSpy.count, 1);
        }
        function test_setupDialog_data() {
            return [{ tag: "fluent", style: "fluent-dark" }, { tag: "tibia", style: "tibia-ui" }];
        }
        function test_setupDialog(data) {
            Backend.uiTheme.style = data.style;
            dialog.appIndex = 0;
            dialog.open();
            tryVerify(() => dialog.opened);
            compare(dialog.width, 600);
            mouseClick(locate("aiConnectEnabled"), 5, 5);
            compare(ai.enabled, true);
            compare(locate("aiConnectSetup").text, "setup for claude-code");
            mouseClick(locate("aiConnectApp1"));
            compare(locate("aiConnectSetup").text, "setup for json");
            mouseClick(locate("aiConnectClose"));
            tryVerify(() => !dialog.opened);
        }
    }
}
