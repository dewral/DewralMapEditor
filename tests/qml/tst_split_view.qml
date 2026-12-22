import QtQuick
import QtTest
import Tibia 1.0
import "../../editor/qml/components" as Components
import "../../editor/qml/controllers"
import "../../editor/qml/objects" as Objects

Item {
    width: 1000
    height: 700

    QtObject {
        id: prefs
        property int splitObjectsWidth: 0
        property string brushSizeDock: "palette"
        property string toolsDock: "palette"
        property bool showIngamePreviewWindow: false
    }
    SplitViewController { id: split; settings: prefs; windowWidth: 1920; paletteWidth: 285 }
    Item {
        id: map
        property int brushRadius: 0
        property bool brushCircle: false
        property int selectionCount: 0
        property bool hasClipboard: false
        property bool weatherEditing: false
        property bool showAnimations: false
    }
    Components.FluentFileBar { id: bar; width: parent.width; height: implicitHeight; mapView: map; settings: prefs }
    Objects.ItemInspector { id: inspector; y: 100; width: 440; height: 600 }
    SignalSpy { id: requested; target: bar; signalName: "workspaceModeRequested" }

    TestCase {
        name: "SplitView"
        when: windowShown

        function find(parent, name) {
            if (parent.objectName === name)
                return parent;
            for (let i = 0; i < parent.children.length; ++i) {
                const found = find(parent.children[i], name);
                if (found)
                    return found;
            }
            return null;
        }
        function init() {
            prefs.splitObjectsWidth = 0;
            split.mode = "map";
            split.objectsActive = false;
            split.windowWidth = 1920;
            split.paletteWidth = 285;
            requested.clear();
        }
        function test_only_split_takes_width_from_the_map() {
            compare(split.extent, 0);
            split.mode = "objects";
            compare(split.extent, 0);
            verify(split.objectsOwnKeyboard);
            split.mode = "split";
            compare(split.extent, split.objectsWidth + split.handleWidth);
        }
        function test_keyboard_follows_the_active_half() {
            split.mode = "split";
            verify(!split.objectsOwnKeyboard);
            split.objectsActive = true;
            verify(split.objectsOwnKeyboard);
            split.mode = "map";
            verify(!split.objectsOwnKeyboard);
        }
        function test_resize_keeps_both_halves_usable() {
            split.mode = "split";
            split.resizeObjects(5000);
            verify(split.windowWidth - split.extent - split.paletteWidth >= split.minimumMapWidth);
            split.resizeObjects(10);
            compare(split.objectsWidth, split.minimumObjectsWidth);
            split.resetWidth();
            compare(split.objectsWidth, Math.round(1920 * split.automaticShare));
        }
        function test_narrow_window_squeezes_palette_then_shows_map_alone() {
            split.mode = "split";
            split.windowWidth = 1100;
            verify(split.splitShown);
            verify(split.maximumPaletteWidth < 285);
            verify(split.maximumPaletteWidth >= split.minimumPaletteWidth);
            split.windowWidth = 900;
            verify(!split.objectsShown);
            verify(!split.objectsOwnKeyboard);
            split.paletteWidth = 0;
            verify(split.splitShown);
        }
        function test_topbar_requests_and_marks_modes() {
            Backend.uiTheme.style = "fluent-dark";
            for (const mode of ["split", "objects", "map"]) {
                const button = find(bar, "topbarMode_" + mode);
                button.clicked();
                compare(requested.signalArguments[requested.count - 1][0], mode);
                bar.workspaceMode = mode;
                compare(button.checked, true);
            }
            bar.splitAvailable = false;
            verify(!find(bar, "topbarMode_split").enabled);
            bar.splitAvailable = true;
        }
        function test_stacked_inspector_puts_preview_above_properties() {
            const preview = find(inspector, "objectPreviewPanel");
            const properties = find(inspector, "objectPropertiesPanel");
            const texture = find(inspector, "objectTextureRow");
            inspector.stacked = true;
            tryVerify(() => properties.y >= preview.height && properties.width === inspector.width);
            verify(properties.y + properties.height <= inspector.height + 1);
            verify(!texture.visible);
            inspector.textureFieldsOpen = true;
            verify(texture.visible);
            inspector.stacked = false;
            tryVerify(() => properties.x >= preview.width);
        }
    }
}
