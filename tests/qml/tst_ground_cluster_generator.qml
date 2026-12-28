import QtQuick
import QtTest
import Tibia 1.0
import "../../editor/qml/dialogs" as Dialogs

Item {
    width: 1000; height: 900
    QtObject {
        id: controller
        property bool groundClusterStampActive: false
        property int groundClusterStampSeed: 1
        property var captured: ({})
        function cancelGroundClusterStamp() { groundClusterStampActive = false; }
        function createGroundClusterStamp(options) {
            captured = options;
            groundClusterStampSeed = options.seed;
            groundClusterStampActive = true;
            return {success: true, clusterCount: 2, count: 10,
                    seed: options.seed, decorationCount: 0,
                    groundCounts: [{name: "cave floor", count: 10}]};
        }
    }
    Dialogs.GroundClusterGeneratorDialog { id: dialog; mapCtrl: controller }
    TestCase {
        name: "GroundClusterGenerator"
        when: windowShown
        function test_packNamesSkipTakenOnes() {
            const previous = Backend.brushStore;
            Backend.brushStore = Qt.createQmlObject("import QtQuick; QtObject { function doodadBrushNames() { return ['cave', 'cave 01', 'cave 03']; } }", dialog);
            compare(dialog.freePrefabNames("cave", 3), ["cave 02", "cave 04", "cave 05"]);
            compare(dialog.freePrefabNames("cave", 1), ["cave 02"]);
            compare(dialog.freePrefabNames("swamp", 1), ["swamp"]);
            Backend.brushStore = previous;
        }
        function test_options() {
            dialog.open();
            tryCompare(dialog, "opened", true);
            verify(findChild(dialog, "clusterGeneratorScroll").contentHeight > 300);
            verify(findChild(dialog, "clusterGroundA") !== null);
            dialog.createStamp();
            compare(controller.captured.grounds.length, 1);
            compare(controller.captured.grounds[0].name, "cave floor");
            compare(controller.captured.minimumRadius, 2);
            compare(controller.captured.maximumRadius, 7);
            verify(dialog.opened);
            dialog.close();
            tryCompare(controller, "groundClusterStampActive", false);
        }
    }
}
