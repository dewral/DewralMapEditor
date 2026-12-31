import QtQuick
import QtQuick.Controls
import QtTest
import Tibia 1.0
import "../../editor/qml/dialogs" as Dialogs

Item {
    id: root
    width: 1000; height: 820
    QtObject { id: mapStub; property int floor: 7 }
    Dialogs.TileMapGenDialog { id: dialog; mapCtrl: mapStub }
    TestCase {
        name: "TileMapGenerator"
        when: windowShown
        function field(name) {
            const item = findChild(dialog, name);
            verify(item !== null, name);
            return item;
        }
        function init() {
            Backend.uiTheme.style = "fluent-dark";
            Backend.tileMapGen.busy = false;
            Backend.tileMapGen.previewReady = false;
            Backend.tileMapGen.available = true;
            Backend.tileMapGen.applied = 0;
            Backend.tileMapGen.errorDetails = "";
            Backend.tileMapGenProfiles.profiles = [];
            Backend.tileMapGen.materialChoices = {
                grounds: [
                    {
                        name: "cave floor",
                        label: "cave floor",
                        serverId: 100,
                        clientId: 200,
                        walking: true,
                        blocking: false
                    },
                    {
                        name: "wooden floor",
                        label: "wooden floor",
                        serverId: 102,
                        clientId: 202,
                        walking: true,
                        blocking: false
                    },
                    {
                        name: "rock",
                        label: "rock",
                        serverId: 101,
                        clientId: 201,
                        walking: false,
                        blocking: true
                    }
                ],
                floors: ["cave floor", "wooden floor"],
                backgrounds: ["rock"],
                walls: [],
                decorations: [],
                monsters: ["Rat", "Orc", "Troll", "Wolf", "Dragon", "Demon"]
            };
            dialog.open();
            dialog.monsters = [];
            dialog.activeProfileId = "";
            field("tileMapProfileName").text = "";
            field("tileMapFloor").currentIndex = 0;
            field("tileMapBackground").currentIndex = 0;
            field("tileMapWidth").value = 96;
            field("tileMapHeight").value = 80;
            field("tileMapFloors").value = 1;
            field("tileMapDownStair").value = 0;
            field("tileMapUpStair").value = 0;
            field("tileMapDestination").currentIndex = 0;
            field("tileMapStyle").currentIndex = 0;
            field("tileMapSeed").text = "fixed-seed";
            field("tileMapWorkflow").currentIndex = 0;
            wait(20);
        }
        function cleanup() {
            dialog.close();
            Backend.tileMapGen.cancel();
            Backend.sprReader.generatorPreviewSprites = false;
            Backend.otbReader.generatorPreviewMetadata = false;
        }
        function test_settlementFloorsMaterialsAndProfile() {
            field("tileMapStyle").currentIndex = 3;
            field("settlementUpperLevels").value = 2;
            field("settlementBasementLevels").value = 1;
            field("settlementStreet").currentIndex = 2;
            const options = dialog.generationOptions();
            compare(options.generator, "settlement");
            compare(options.floors, 4);
            compare(options.z, 7);
            compare(options.settlement.materials.street, "wooden floor");
            field("tileMapProfileName").text = "Stone town";
            dialog.saveProfile(false);
            const id = dialog.activeProfileId;
            field("settlementUpperLevels").value = 0;
            dialog.loadProfile(id);
            compare(dialog.generationOptions().settlement.upper_levels, 2);
            compare(dialog.generationOptions().settlement.materials.street, "wooden floor");
        }
        function test_settlementBlueprintAndSecrets() {
            field("tileMapStyle").currentIndex = 3;
            field("settlementApiKey").text = "private-test-key";
            dialog.pendingAiContext = dialog.aiContextKey;
            Backend.tileMapGen.aiPlanReady({summary:"A town",context_digest:"test"});
            verify(dialog.aiBlueprint !== null);
            verify(JSON.stringify(dialog.generationOptions()).indexOf("private-test-key") < 0);
            field("tileMapSeed").text = "local-variation";
            verify(dialog.aiBlueprint !== null);
            field("tileMapWidth").value += 1;
            compare(dialog.aiBlueprint, null);
        }
        function test_generatePreviewApply() {
            const apply = field("applyTileMap");
            verify(!apply.enabled);
            field("tileMapStyle").currentIndex = 1;
            field("tileMapX").value = 1200;
            field("tileMapY").value = 1300;
            mouseClick(field("generateTileMap"));
            verify(Backend.tileMapGen.busy);
            const options = Backend.tileMapGen.lastOptions;
            compare(options.generator, "cave");
            compare(options.width, 96);
            compare(options.height, 80);
            compare(options.seed, "fixed-seed");
            compare(options.palette.floor, "cave floor");
            compare(options.x, 1200);
            compare(options.y, 1300);
            compare(options.z, 7);
            verify(options.placement);
            compare(options.settings.cave_density, 0.48);
            verify(!apply.enabled);
            verify(!field("tileMapWidth").enabled);
            Backend.tileMapGen.busy = false;
            Backend.tileMapGen.previewReady = true;
            tryCompare(apply, "enabled", true);
            mouseClick(apply);
            compare(Backend.tileMapGen.applied, 1);
            verify(!apply.enabled);
        }
        function test_editDiscardsPreview() {
            Backend.tileMapGen.previewReady = true;
            field("tileMapX").value += 1;
            tryCompare(Backend.tileMapGen, "previewReady", false);
            verify(!field("applyTileMap").enabled);
        }
        function test_cancelAndClose() {
            mouseClick(field("generateTileMap"));
            verify(Backend.tileMapGen.busy);
            mouseClick(field("cancelTileMap"));
            verify(!Backend.tileMapGen.busy);
            mouseClick(field("generateTileMap"));
            verify(Backend.tileMapGen.busy);
            dialog.close();
            verify(!Backend.tileMapGen.busy);
            verify(!Backend.tileMapGen.previewReady);
        }
        function test_largeMapNeedsNewDocument() {
            field("tileMapWidth").value = 1000;
            field("tileMapHeight").value = 1000;
            verify(!field("generateTileMap").enabled);
            field("tileMapDestination").currentIndex = 1;
            verify(field("generateTileMap").enabled);
            dialog.generate();
            verify(!Backend.tileMapGen.lastOptions.placement);
        }
        function test_multipleFloorsNeedStairsAndSpace() {
            field("tileMapFloors").value = 2;
            verify(!field("generateTileMap").enabled);
            field("tileMapDownStair").value = 100;
            field("tileMapUpStair").value = 101;
            verify(field("generateTileMap").enabled);
            field("tileMapZ").value = 15;
            verify(!field("generateTileMap").enabled);
        }
        function test_emptyMaterialsAndMissingGenerator() {
            Backend.tileMapGen.available = false;
            verify(!field("generateTileMap").enabled);
            Backend.tileMapGen.available = true;
            Backend.tileMapGen.materialChoices = {grounds:[],floors: [], backgrounds: [], walls: [], decorations: [], monsters: []};
            dialog.refreshMaterials();
            field("tileMapFloor").currentIndex = -1;
            verify(!field("generateTileMap").enabled);
        }
        function test_groundChoicesAndSprites() {
            const floor = field("tileMapFloor"),
                background = field("tileMapBackground");
            compare(floor.count, 2);
            compare(background.count, 2);
            compare(floor.currentName, "cave floor");
            background.currentIndex = 1;
            compare(dialog.generationOptions().palette.background, "rock");
            Backend.otbReader.generatorPreviewMetadata = true;
            Backend.sprReader.generatorPreviewSprites = true;
            tryVerify(() => String(field("tileMapFloorSelectedSprite").source).length > 0);
            floor.popup.open();
            wait(50);
            const firstRow = floor.popup.contentItem.itemAtIndex(0);
            verify(firstRow !== null);
            verify(String(firstRow.contentItem.children[0].source).length > 0);
            mouseClick(floor.popup.contentItem.itemAtIndex(1));
            tryCompare(floor, "currentIndex", 1);
            compare(dialog.generationOptions().palette.floor, "wooden floor");
            floor.popup.close();
        }
        function test_wallChoicesAndSprites() {
            Backend.tileMapGen.materialChoices.wallChoices = [
                { name: "stone wall", label: "stone wall", serverId: 103, clientId: 203, usable: true },
                { name: "wooden wall", label: "wooden wall", serverId: 104, clientId: 204, usable: true }
            ];
            dialog.refreshMaterials();
            const wall = field("tileMapWall");
            compare(wall.count, 3);
            wall.currentIndex = 0;
            compare(dialog.generationOptions().palette.wall, "");
            compare(String(field("tileMapWallSelectedSprite").source), "");
            Backend.sprReader.generatorPreviewSprites = true;
            wall.currentIndex = 1;
            compare(dialog.generationOptions().palette.wall, "stone wall");
            tryVerify(() => String(field("tileMapWallSelectedSprite").source).length > 0);
            wall.popup.open();
            wait(50);
            const row = wall.popup.contentItem.itemAtIndex(1);
            verify(row !== null && String(row.contentItem.children[0].source).length > 0);
            mouseClick(wall.popup.contentItem.itemAtIndex(2));
            tryCompare(wall, "currentIndex", 2);
            compare(dialog.generationOptions().palette.wall, "wooden wall");
            wall.popup.close();
            field("tileMapProfileName").text = "Wall preview recipe";
            dialog.saveProfile(false);
            const id = dialog.activeProfileId;
            wall.currentIndex = 0;
            dialog.loadProfile(id);
            compare(wall.currentName, "wooden wall");
            Backend.tileMapGen.materialChoices.wallChoices.reverse();
            dialog.refreshMaterials();
            compare(wall.currentName, "wooden wall");
        }
        function test_liveBrushRefreshPreservesSelection() {
            field("tileMapFloor").currentIndex = 1;
            Backend.tileMapGen.materialChoices = {
                grounds: [
                    { name: "grass", label: "grass", serverId: 100, clientId: 200, walking: true },
                    {
                        name: "wooden floor",
                        label: "wooden floor",
                        serverId: 102,
                        clientId: 202,
                        walking: true
                    }
                ],
                floors: [],
                backgrounds: [],
                walls: [],
                decorations: [],
                monsters: []
            };
            Backend.brushStore.brushesChanged();
            compare(field("tileMapFloor").currentName, "wooden floor");
            compare(field("tileMapFloor").model[0].name, "grass");
        }
        function test_materialRefreshKeepsDecoration() {
            const choices = Object.assign({}, Backend.tileMapGen.materialChoices);
            const setDecorations = names => {
                Backend.tileMapGen.materialChoices = Object.assign({}, choices, {decorations: names});
                Backend.brushStore.brushesChanged();
            };
            const chosen = () => Array.from(dialog.generationOptions().palette.decorations);
            const decoration = field("tileMapDecoration");
            setDecorations(["Bushes", "Stones"]);
            compare(chosen(), []);
            decoration.currentIndex = 2;
            compare(chosen(), ["Stones"]);
            setDecorations(["Bushes", "Flowers", "Stones"]);
            compare(chosen(), ["Stones"]);
            compare(decoration.model, ["None", "Bushes", "Flowers", "Stones"]);
            setDecorations(["Bushes"]);
            compare(chosen(), ["Stones"]);
            decoration.currentIndex = 0;
            setDecorations(["Bushes", "Trees"]);
            compare(chosen(), []);
            compare(decoration.model, ["None", "Bushes", "Trees"]);
        }
        function test_weightedMonstersLimitAndRemove() {
            for (let i = 0; i < 6; ++i) dialog.addMonster();
            compare(dialog.monsters.length, 5);
            verify(!field("addTileMapMonster").enabled);
            dialog.editMonster(0, "weight", 80);
            dialog.editMonster(1, "weight", 20);
            const list = dialog.generationOptions().palette.creatures;
            compare(list.length, 5);
            compare(list[0].weight, 80);
            compare(list[1].weight, 20);
            compare(new Set(list.map(entry => entry.name)).size, 5);
            dialog.removeMonster(2);
            compare(dialog.monsters.length, 4);
            verify(field("addTileMapMonster").enabled);
            verify(dialog.monsterChoices(1).indexOf(dialog.monsters[0].name) < 0);
        }
        function test_profileRestoresCompleteRecipeAndUpdates() {
            field("tileMapProfileName").text = "Hunting profile";
            field("tileMapBackground").currentIndex = 1;
            dialog.addMonster();
            dialog.addMonster();
            dialog.editMonster(0, "weight", 75);
            const recipe = JSON.stringify(dialog.generationOptions());
            dialog.saveProfile(false);
            const id = dialog.activeProfileId;
            verify(id.length > 0);
            compare(Backend.tileMapGenProfiles.profiles.length, 1);
            field("tileMapWidth").value = 200;
            dialog.monsters = [];
            dialog.loadProfile(id);
            compare(JSON.stringify(dialog.generationOptions()), recipe);
            const stored = JSON.parse(JSON.stringify(Backend.tileMapGenProfiles.load(id)));
            Object.assign(stored.options.settings, {
                rooms: 18,
                room_min: 8,
                room_max: 23,
                corridor_width: 5,
                loops: 0.45,
                cave_density: 0.6,
                smoothing: 7,
                chamber_size: 19,
                terrain_scale: 256,
                water: 0.2,
                lava: 0.1,
                decoration_density: 0.08,
                spawn_density: 0.012,
                spawn_spacing: 16,
                spawn_radius: 5,
                respawn_seconds: 180,
                safe_radius: 12
            });
            Backend.tileMapGenProfiles.save(stored, id);
            dialog.loadProfile(id);
            compare(
                JSON.stringify(dialog.generationOptions().settings),
                JSON.stringify(stored.options.settings)
            );
            field("tileMapWidth").value = 120;
            dialog.saveProfile(false);
            compare(Backend.tileMapGenProfiles.profiles.length, 1);
            compare(Backend.tileMapGenProfiles.load(id).options.width, 120);
            dialog.saveProfile(true);
            compare(Backend.tileMapGenProfiles.profiles.length, 2);
        }
        function test_themeLayout_data() {
            return ["fluent-dark", "tibia-ui"].map(style => ({tag: style, style: style}));
        }
        function test_incompatibleSavedBrushDisablesGeneration() {
            dialog.selectGround(field("tileMapFloor"), "rock");
            compare(field("tileMapFloor").currentName, "rock");
            verify(!field("generateTileMap").enabled);
            dialog.selectGround(field("tileMapFloor"), "cave floor");
            verify(field("generateTileMap").enabled);
            dialog.selectGround(field("tileMapBackground"), "cave floor");
            verify(!field("generateTileMap").enabled);
        }
        function test_completeErrorCanBeReadAndCopied() {
            const traceback =
                "Tile Map Generator failed (exit 1).\nTraceback (most recent call last):\n  File launcher.py, line 12\n  File tilemapgen/cli.py, line 48\nGenerationError: the selected background must block walking";
            Backend.tileMapGen.errorDetails = traceback;
            Backend.tileMapGen.status =
                "Tile Map Generator failed (exit 1).\nthe selected background must block walking";
            Backend.tileMapGen.changed();
            compare(field("tileMapStatus").text, Backend.tileMapGen.status);
            mouseClick(field("tileMapShowError"));
            tryCompare(field("tileMapErrorDetails"), "visible", true);
            compare(field("tileMapErrorDetails").text, traceback);
            mouseClick(field("tileMapCopyError"));
            compare(Backend.fileTools.text, traceback);
        }
        function test_themeLayout(data) {
            Backend.uiTheme.style = data.style;
            wait(50);
            const button = field("generateTileMap");
            verify(button.width > 20);
            verify(button.height > 15);
            const bottom = button.mapToItem(dialog.contentItem, 0, button.height).y;
            verify(bottom <= dialog.contentItem.height + 1, "Footer must fit in the dialog");
            if (data.style === "fluent-dark") {
                grabImage(root).save("tmp/tile-map-generator.png");
            }
        }
    }
}
