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
        name: "ObjectFrameDurations"
        when: windowShown

        function resetEditor(category, durationsEnabled, detailsOverrides, durationMap) {
            Backend.objectEditor.loaded = true;
            Backend.objectEditor.category = category;
            Backend.objectEditor.selected = 0;
            Backend.objectEditor.serverId = -1;
            Backend.objectEditor.info = {
                folder: "test-" + Math.random(),
                version: 10.98,
                spriteDimension: "32x32",
                otb: false,
                durations: durationsEnabled,
                groups: true
            };
            Backend.objectEditor.frameDurationData = durationMap || ({});
            Backend.objectEditor.frameDurationCalls = [];
            Backend.objectEditor.details = Object.assign({
                itemId: 1032,
                title: "Outfit 1032",
                itemWidth: 1,
                itemHeight: 1,
                layers: 1,
                frames: 4,
                patternX: 4,
                patternY: 1,
                patternZ: 1,
                spriteIds: [1, 2, 3, 4],
                frameGroupCount: 1,
                frameGroups: []
            }, detailsOverrides || {});
            Backend.objectEditor.changed();
            wait(20);
        }

        function test_outfit_with_animation_shows_and_edits_frame_duration() {
            resetEditor(1, true, {
                itemId: 1032,
                frameGroupCount: 2,
                frameGroups: [
                    {type: 0, itemWidth: 3, itemHeight: 3, cropSize: 32, layers: 2, frames: 24, patternX: 4, patternY: 1, patternZ: 1, spriteIds: [1]},
                    {type: 1, itemWidth: 3, itemHeight: 3, cropSize: 32, layers: 2, frames: 1, patternX: 4, patternY: 1, patternZ: 1, spriteIds: [2]}
                ]
            }, {
                "1:1032:0:0": {minimum: 300, maximum: 300},
                "1:1032:0:1": {minimum: 250, maximum: 350}
            });

            const controls = findChild(inspector, "frameDurationControls");
            const minSpin = findChild(inspector, "minimumFrameDuration");
            const maxSpin = findChild(inspector, "maximumFrameDuration");
            verify(controls !== null);
            verify(minSpin !== null);
            verify(maxSpin !== null);
            verify(controls.visible);
            compare(minSpin.value, 300);
            compare(maxSpin.value, 300);

            inspector.previewFrame = 1;
            compare(minSpin.value, 250);
            compare(maxSpin.value, 350);

            minSpin.value = 400;
            minSpin.valueModified();
            compare(maxSpin.value, 400);
            compare(Backend.objectEditor.frameDurationCalls.length, 1);
            compare(Backend.objectEditor.frameDurationCalls[0].category, 1);
            compare(Backend.objectEditor.frameDurationCalls[0].objectId, 1032);
            compare(Backend.objectEditor.frameDurationCalls[0].group, 0);
            compare(Backend.objectEditor.frameDurationCalls[0].frame, 1);
            compare(Backend.objectEditor.frameDurationCalls[0].minimum, 400);
            compare(Backend.objectEditor.frameDurationCalls[0].maximum, 400);

            // Switching to a 1-frame outfit group hides duration controls.
            inspector.outfitGroup = 1;
            verify(!controls.visible);
        }

        function test_visibility_across_categories_and_flags() {
            const controls = findChild(inspector, "frameDurationControls");
            verify(controls !== null);

            // Animated missile (category 3) with durations enabled -> visible.
            resetEditor(3, true, {itemId: 12, frames: 3});
            verify(controls.visible);

            // Animated outfit with durations disabled -> hidden.
            resetEditor(1, false, {
                itemId: 1032,
                frameGroupCount: 1,
                frameGroups: [{type: 0, itemWidth: 1, itemHeight: 1, layers: 1, frames: 4, patternX: 4, patternY: 1, patternZ: 1, spriteIds: [1]}]
            });
            verify(!controls.visible);

            // Single-frame item with durations enabled -> hidden.
            resetEditor(0, true, {itemId: 100, frames: 1});
            verify(!controls.visible);
        }
    }
}
