import QtQuick
import QtTest
import Tibia 1.0
import "../../editor/qml/objects" as Objects

Item {
    width: 960
    height: 760

    Objects.ItemInspector {
        id: inspector
        anchors.fill: parent
    }

    TestCase {
        name: "ObjectPendingDrafts"
        when: windowShown

        function selectItem(itemId) {
            Backend.objectEditor.details = Object.assign({}, Backend.objectEditor.details, {itemId: itemId});
            Backend.objectEditor.changed();
        }

        function init() {
            Backend.objectEditor.info = {folder: "test-" + Math.random(), version: 10.98, spriteDimension: "32x32", otb: false, durations: false};
            selectItem(100);
        }

        function test_removed_selected_object_leaves_no_draft() {
            inspector.edit("isContainer", true);
            compare(inspector.pendingObjectCount, 1);
            Backend.objectEditor.objectRemoved(0, 100);
            selectItem(101);
            compare(inspector.pendingObjectCount, 0);
            verify(inspector.applyPending());
        }

        function test_removal_keeps_drafts_of_other_objects() {
            inspector.edit("isContainer", true);
            selectItem(101);
            inspector.edit("isStackable", true);
            selectItem(102);
            compare(inspector.pendingObjectCount, 2);
            Backend.objectEditor.objectRemoved(0, 101);
            compare(Object.keys(inspector.pendingObjectKeys), ["0:100"]);
        }

        function test_server_attributes_survive_selection_change() {
            Backend.objectEditor.serverId = 500;
            Backend.objectEditor.serverAttributes = {speed: 0, name: "Sword"};
            inspector.resetServer();
            inspector.editServer("speed", 150);
            Backend.objectEditor.serverAttributes = {speed: 20, name: "Shield"};
            selectItem(101);
            compare(inspector.serverDraft.speed, 20);
            compare(Object.keys(inspector.serverChanges).length, 0);
            compare(Object.keys(inspector.pendingObjectKeys), ["0:100"]);
            Backend.objectEditor.serverAttributes = {speed: 0, name: "Sword"};
            selectItem(100);
            compare(inspector.serverDraft.speed, 150);
            compare(inspector.serverDraft.name, "Sword");
            compare(inspector.pendingObjectCount, 1);

            selectItem(101);
            Backend.objectEditor.serverCalls = [];
            verify(inspector.applyPending());
            compare(Backend.objectEditor.serverCalls, [{clientId: 100, values: {speed: 150}}]);
            compare(inspector.pendingObjectCount, 0);

            selectItem(100);
            inspector.editServer("speed", 90);
            selectItem(101);
            Backend.objectEditor.objectRemoved(0, 100);
            compare(inspector.pendingObjectCount, 0);
            Backend.objectEditor.serverId = -1;
        }

        function test_legacy_client_locks_fields_it_cannot_store() {
            Backend.objectEditor.info = Object.assign({}, Backend.objectEditor.info, {version: 7.4});
            verify(!inspector.fieldEditable("offsetX"));
            verify(inspector.fieldEditable("hasOffset"));
            inspector.placement(2);
            compare(inspector.changes.isGroundBorder, false);
            compare(inspector.changes.isOnBottom, true);
        }
    }
}
