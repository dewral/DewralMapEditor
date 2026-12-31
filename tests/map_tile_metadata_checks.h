#pragma once

#include "../editor/preview/ingamepreviewscene.h"
#include "minimapview.h"

#include <QMouseEvent>
#include <QWheelEvent>

/** Map view driven by pointer events, as the user works with it. */
class PointerMapView : public MapView {
public:
    using MapView::wheelEvent;

    PointerMapView(OtbReader &otb, DatReader &dat, SprReader &spr, OtbmReader &map)
    {
        setOtb(&otb);
        setDat(&dat);
        setSpr(&spr);
        setOtbm(&map);
        setSize({640, 640});
        setTileSize(32);
        centerOnPosition(100, 100, 7);
        setSelectionMode(true);
    }

    void click(int x, int y, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        const QPointF point((x + 0.5 - renderOriginX()) * tileSize(), (y + 0.5 - renderOriginY()) * tileSize());
        QMouseEvent press(QEvent::MouseButtonPress, point, point, Qt::LeftButton, Qt::LeftButton, modifiers);
        mousePressEvent(&press);
        QMouseEvent release(QEvent::MouseButtonRelease, point, point, Qt::LeftButton, Qt::NoButton, modifiers);
        mouseReleaseEvent(&release);
    }

    void selectWholeTile(int x, int y)
    {
        clearSelection();
        click(x, y, Qt::ShiftModifier);
    }

    void pasteAt(int x, int y)
    {
        startPasting();
        click(x, y);
        setSelectionMode(true);
    }
};

/** Moving, copying and cutting a whole tile takes its house and flags along, as in RME. */
static bool testTileHouseAndFlags(OtbReader &otb, DatReader &dat, SprReader &spr)
{
    constexpr uint32_t flags = uint32_t(OtbmTileFlag::TileProtection) | uint32_t(OtbmTileFlag::TileNoLogout);
    OtbmReader map;
    if (!map.newMap(1024, 1024, 860, 2, 22)) return false;
    const int house = map.addHouse(1);
    if (house <= 0 || !map.placeItem(100, 100, 7, 1000, 0, false, true)
        || !map.setHouseTileAt(100, 100, 7, house) || !map.setTileFlags(100, 100, 7, flags))
        return false;
    PointerMapView view(otb, dat, spr, map);
    const auto carries = [&](int x, int y, uint32_t expectedHouse, uint32_t expectedFlags) {
        const OtbmTile *tile = map.tileAt(x, y, 7);
        return (tile ? tile->house_id : 0) == expectedHouse && (tile ? tile->flags : 0) == expectedFlags;
    };
    const uint32_t houseId = uint32_t(house);

    view.selectWholeTile(100, 100);
    if (!require(view.selectionCount() == 1, "The house tile was not selected")) return false;
    view.moveSelection(3, 0);
    if (!require(carries(103, 100, houseId, flags) && carries(100, 100, 0, 0),
            "Moving a tile left its house or flags behind"))
        return false;
    view.undo();
    if (!require(carries(100, 100, houseId, flags) && carries(103, 100, 0, 0),
            "Undoing a move did not restore the house and flags"))
        return false;

    view.selectWholeTile(100, 100);
    view.copySelection();
    view.pasteAt(105, 102);
    if (!require(carries(105, 102, houseId, flags) && carries(100, 100, houseId, flags),
            "The pasted tile lost its house or flags"))
        return false;

    view.selectWholeTile(105, 102);
    view.cutSelection();
    if (!require(carries(105, 102, 0, 0), "Cutting a tile kept its house or flags")) return false;
    view.pasteAt(106, 103);
    if (!require(carries(106, 103, houseId, flags), "A cut tile was pasted without house or flags"))
        return false;

    OtbmReader other;
    if (!other.newMap(1024, 1024, 860, 2, 22) || !other.placeItem(100, 100, 7, 1000, 0, false, true)) return false;
    view.setOtbm(&other);
    view.centerOnPosition(100, 100, 7);
    view.pasteAt(102, 101);
    const OtbmTile *foreign = other.tileAt(102, 101, 7);
    const bool passed = require(foreign && foreign->house_id == 0 && foreign->flags == flags,
        "Pasting into another map must keep the flags but not the foreign house");
    view.setOtbm(nullptr);
    return passed;
}

/** Cutting a tile that only holds a house or flags is an edit like any other: the view redraws and reports it. */
static bool testCutRefreshesHouseAndFlags(OtbReader &otb, DatReader &dat, SprReader &spr)
{
    OtbmReader map;
    if (!map.newMap(1024, 1024, 860, 2, 22)) return false;
    const int house = map.addHouse(1);
    if (house <= 0 || !map.setHouseTileAt(100, 100, 7, house) || !map.setHouseTileAt(102, 100, 7, house)
        || !map.clearHouseTileAt(102, 100, 7)
        || !map.setTileFlags(102, 100, 7, uint32_t(OtbmTileFlag::TileNoLogout)))
        return false;
    PointerMapView view(otb, dat, spr, map);
    int updates = 0;
    QObject::connect(&view, &MapView::contentUpdated, &view, [&updates] { ++updates; });
    for (int x : {100, 102}) {
        view.selectWholeTile(x, 100);
        updates = 0;
        view.cutSelection();
        const OtbmTile *tile = map.tileAt(x, 100, 7);
        if (!require(!tile || (tile->house_id == 0 && tile->flags == 0), "Cutting kept the house or flags")
            || !require(updates > 0, "Cutting a tile with only a house or flags did not refresh the view"))
            return false;
    }
    view.setOtbm(nullptr);
    return true;
}

/** NPC areas disappear with Delete and Cut like monster areas do. */
static bool testNpcAreaRemoval(OtbReader &otb, DatReader &dat, SprReader &spr)
{
    OtbmReader map;
    if (!map.newMap(1024, 1024, 860, 2, 22, 1)) return false;
    for (int x : {100, 102})
        if (!map.placeItem(x, 100, 7, 1000, 0, false, true) || !map.setNpcSpawnAt(x, 100, 7, 3)) return false;
    PointerMapView view(otb, dat, spr, map);
    view.selectWholeTile(100, 100);
    view.deleteSelectedTop();
    if (!require(map.npcSpawnRadiusAt(100, 100, 7) == 0, "Delete left the NPC area on the map")) return false;
    view.undo();
    if (!require(map.npcSpawnRadiusAt(100, 100, 7) == 3, "Undo did not restore the NPC area")) return false;
    view.selectWholeTile(102, 100);
    view.cutSelection();
    if (!require(map.npcSpawnRadiusAt(102, 100, 7) == 0, "Cut left the NPC area on the map")) return false;
    view.setOtbm(nullptr);
    return true;
}

/** The NPC brush adds an NPC area on Canary maps and a spawn, shared with monsters, on other maps. */
static bool testNpcBrushArea(OtbReader &otb, DatReader &dat, SprReader &spr, CreatureStore &creatures)
{
    QTemporaryDir directory;
    const auto monsterCenters = [&](OtbmReader &map) {
        const QString path = directory.filePath(QStringLiteral("npc.otbm"));
        if (!map.saveFile(path)) return -1;
        QFile file(directory.filePath(map.spawnFile()));
        return file.open(QIODevice::ReadOnly) ? int(file.readAll().count("centerx")) : 0;
    };
    for (bool canary : {false, true}) {
        OtbmReader map;
        if (!map.newMap(1024, 1024, 860, 2, 22, canary ? 1 : 0)) return false;
        for (int x : {100, 101, 104})
            if (!map.placeItem(x, 100, 7, 1000, 0, false, true)) return false;
        PointerMapView view(otb, dat, spr, map);
        view.setCreatureStore(&creatures);
        view.setSelectionMode(false);
        view.selectCreatureBrush(QStringLiteral("Alice"), true);
        view.click(100, 100);
        const auto radii = [&](int x) {
            return std::pair(map.tileAt(x, 100, 7)->spawn_radius, map.npcSpawnRadiusAt(x, 100, 7));
        };
        const std::pair<int, int> created = canary ? std::pair(0, 1) : std::pair(1, 0);
        if (!require(map.tileAt(100, 100, 7)->creature_is_npc && radii(100) == created,
                "The NPC brush made the wrong kind of area"))
            return false;
        view.undo();
        if (!require(map.tileAt(100, 100, 7)->creature_name.isEmpty() && radii(100) == std::pair(0, 0),
                "Undo left the area of the NPC"))
            return false;
        view.redo();
        if (!require(map.tileAt(100, 100, 7)->creature_is_npc && radii(100) == created,
                "Redo lost the area of the NPC"))
            return false;
        view.click(101, 100);
        if (!require(map.tileAt(101, 100, 7)->creature_is_npc && radii(101) == std::pair(0, 0),
                "An NPC inside an area got a second one"))
            return false;
        view.selectCreatureBrush(QStringLiteral("Rat"), false);
        view.click(104, 100);
        if (!require(!map.tileAt(104, 100, 7)->creature_is_npc && radii(104) == std::pair(1, 0),
                "The monster brush did not make a monster spawn"))
            return false;
        if (!require(monsterCenters(map) == (canary ? 1 : 2), "The saved monster file has wrong areas"))
            return false;
        view.setOtbm(nullptr);
    }
    return true;
}

/** Item Properties must not shrink areas larger than its own suggestions. */
static bool testLargeSpawnRadius(OtbReader &otb, DatReader &dat, SprReader &spr)
{
    OtbmReader map;
    if (!map.newMap(1024, 1024, 860, 2, 22) || !map.placeItem(100, 100, 7, 1000, 0, false, true)
        || !map.setSpawnAt(100, 100, 7, 30))
        return false;
    PointerMapView view(otb, dat, spr, map);
    if (!require(view.setContextAt(100, 100, 7, 0), "Could not open the spawn tile")) return false;
    view.setContextSpawnRadius(30);
    if (!require(map.tileAt(100, 100, 7)->spawn_radius == 30, "Confirming the radius shrank the area")) return false;
    if (!require(view.setContextSpawnRadius(31) && map.tileAt(100, 100, 7)->spawn_radius == 31,
            "A radius above 15 was not stored"))
        return false;
    view.setOtbm(nullptr);
    return true;
}

/** Creature names in the game preview use the client's colours: green for monsters, blue for NPCs. */
static bool testPreviewNameColours(MapView &view, int x, int y, const QString &monster, const QString &npc)
{
    IngamePreviewState state;
    state.x = x;
    state.y = y;
    state.visualX = x;
    state.visualY = y;
    IngamePreviewScene scene;
    QHash<QString, QVariant> bitmaps;
    for (const QVariant &label : scene.build(&view, state).labels)
        bitmaps.insert(label.toMap()["name"].toString(), label.toMap()["nameSource"]);
    return require(bitmaps.value(monster) == scene.nameBitmap(monster, false)["nameSource"]
            && bitmaps.value(npc) == scene.nameBitmap(npc, true)["nameSource"]
            && scene.nameBitmap(npc, true)["nameSource"] != scene.nameBitmap(npc, false)["nameSource"],
        "Creature names in the game preview have wrong colours");
}

/** Touchpads send a wheel notch in many small parts; the map and the minimap must add them up. */
static bool testTouchpadZoom(OtbReader &otb, DatReader &dat, SprReader &spr)
{
    const auto scroll = [](auto &view, int delta) {
        QWheelEvent event({5, 5}, {5, 5}, {}, {0, delta}, Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false);
        view.wheelEvent(&event);
    };
    OtbmReader map;
    if (!map.newMap(1024, 1024, 860, 2, 22)) return false;
    PointerMapView view(otb, dat, spr, map);
    const int before = view.tileSize();
    for (int part = 0; part < 3; ++part) scroll(view, 30);
    if (!require(view.tileSize() == before, "The map zoomed before a full wheel step")) return false;
    scroll(view, 30);
    const int zoomed = view.tileSize();
    if (!require(zoomed > before, "Four quarter steps did not zoom the map")) return false;
    scroll(view, 90);
    scroll(view, -30);
    if (!require(view.tileSize() == zoomed, "Changing direction used the rest of the previous step")) return false;
    view.setOtbm(nullptr);

    class ScrolledMinimap : public MinimapView {
    public:
        using MinimapView::wheelEvent;
    } minimap;
    minimap.setPxPerTile(2);
    for (int part = 0; part < 4; ++part) scroll(minimap, 30);
    return require(minimap.pxPerTile() == 3, "Four quarter steps did not zoom the minimap");
}
