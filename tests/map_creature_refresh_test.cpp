#include "../editor/preview/ingamepreviewcontroller.h"
#include "mapview.h"
#include "dmedatadir.h"
#include "itemsxmlreader.h"
#include "map_lua_checks.h"
#include "map_generation_edit_checks.h"
#include "map_brush_demo_checks.h"

#include <QDebug>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QThread>

#include <functional>

namespace {
const QColor red(20, 0, 0);
const QColor green(0, 40, 0);
const QColor blue(0, 0, 60);

bool require(bool condition, const char *message)
{
    if (!condition) qCritical().noquote() << message;
    return condition;
}

void appendU16(QByteArray &data, quint16 value)
{
    data.append(static_cast<char>(value & 0xff));
    data.append(static_cast<char>(value >> 8));
}

void appendU32(QByteArray &data, quint32 value)
{
    appendU16(data, value & 0xffff);
    appendU16(data, value >> 16);
}

bool writeFile(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

bool waitUntil(const std::function<bool()> &condition)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < 5000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(1);
    }
    return condition();
}

bool expectOutfits(MapView &view, const QColor &monster, const QColor &npc)
{
    QVector<QColor> expected{red};
    if (monster.isValid()) expected.append(monster);
    expected.append(red);
    if (npc.isValid()) expected.append(npc);
    return require(waitUntil([&] {
        // Request chunks even while sprites are loading, so partially built
        // caches must also be invalidated when queued atlas jobs finish.
        if (view.renderChunkVersion(7, 0) == MapView::kChunkPending)
            view.renderRequestChunk(7, 0);
        std::vector<float> instances;
        if (view.renderCollectChunkInstances(7, 0, false, instances)
                == MapView::kChunkPending || view.atlasBuilding()
            || instances.size() != static_cast<size_t>(expected.size()) * 6)
            return false;
        const QImage atlas = view.renderAtlasUpload(0, 0).image;
        if (atlas.isNull()) return false;
        for (int i = 0; i < expected.size(); ++i) {
            if (atlas.pixelColor(static_cast<int>(instances[i * 6 + 2]),
                                 static_cast<int>(instances[i * 6 + 3])) != expected[i])
                return false;
        }
        return true;
    }), "Placed creatures did not refresh to the expected sprite colors");
}

bool writeAssets(const QTemporaryDir &directory)
{
    QByteArray dat;
    appendU32(dat, 0x12345678);
    appendU16(dat, 102);
    appendU16(dat, 3); // Three outfits.
    dat.append(QByteArray(4, '\0')); // No effects or missiles.
    for (int category = 0; category < 2; ++category) {
        for (quint16 sprite = 1; sprite <= 3; ++sprite) {
            if (category == 0 && sprite == 3) { dat.append(char(25)); appendU16(dat, 8); }
            dat.append(static_cast<char>(0xff));
            dat.append(QByteArray(6, '\1'));
            dat.append(char(category == 0 && sprite == 1 ? 2 : 1));
            appendU16(dat, sprite);
            if (category == 0 && sprite == 1) appendU16(dat, sprite);
        }
    }

    QByteArray otb("OTBI");
    otb.append(static_cast<char>(0xfe));
    otb.append(QByteArray(5, '\0'));
    for (const auto &ids : {qMakePair(1000, 100), qMakePair(5710, 102), qMakePair(1001, 100), qMakePair(1002, 100), qMakePair(1003, 100), qMakePair(1004, 100)}) {
        QByteArray item(1, '\0');
        appendU32(item, ids.first == 1001 ? (1u << 9) : ids.first == 1002 ? (1u << 8) : ids.first == 1003 ? ((1u << 9) | (1u << 4)) : 0);
        item.append(static_cast<char>(0x10));
        appendU16(item, 2);
        appendU16(item, ids.first);
        item.append(static_cast<char>(0x11));
        appendU16(item, 2);
        appendU16(item, ids.second);
        otb.append(static_cast<char>(0xfe));
        for (char byte : item) {
            if (static_cast<uchar>(byte) >= 0xfd) otb.append(static_cast<char>(0xfd));
            otb.append(byte);
        }
        otb.append(static_cast<char>(0xff));
    }
    otb.append(static_cast<char>(0xff));

    QByteArray spr;
    appendU32(spr, 0x12345678);
    appendU16(spr, 3);
    for (quint32 offset : {18u, 30u, 42u}) appendU32(spr, offset);
    for (const QColor &color : {red, green, blue}) {
        spr.append(QByteArray(3, '\0'));
        appendU16(spr, 7);
        appendU16(spr, 0);
        appendU16(spr, 1);
        spr.append(static_cast<char>(color.red()));
        spr.append(static_cast<char>(color.green()));
        spr.append(static_cast<char>(color.blue()));
    }
    return writeFile(directory.filePath(QStringLiteral("test.dat")), dat)
        && writeFile(directory.filePath(QStringLiteral("test.otb")), otb)
        && writeFile(directory.filePath(QStringLiteral("test.spr")), spr);
}

bool animationDependencies(const QTemporaryDir &directory,OtbReader &otb,SprReader &spr)
{
    DatReader dat;dat.setClientVersion(860);
    if(!dat.loadFile(directory.filePath("test.dat")))return false;
    auto *fast=const_cast<ClientItem*>(dat.itemByClientId(100));
    auto *slow=const_cast<ClientItem*>(dat.itemByClientId(102));
    fast->frame_durations={40,40};
    slow->frames=2;slow->sprite_ids.push_back(slow->sprite_ids.front());slow->frame_durations={60000,60000};
    OtbmReader map;map.newMap(64,64,860,2,22);map.placeItem(33,1,7,5710,0,false,true);
    MapView view;view.setOtb(&otb);view.setDat(&dat);view.setSpr(&spr);view.setOtbm(&map);view.setFloor(7);view.setShowAnimations(true);
    const quint64 slowKey=quint64(1)<<32;
    if(!require(waitUntil([&]{if(view.renderChunkVersion(7,slowKey)==MapView::kChunkPending)view.renderRequestChunk(7,slowKey);return !view.atlasBuilding()&&view.renderChunkVersion(7,slowKey)!=MapView::kChunkPending;}),"Slow animation chunk did not build"))return false;
    const auto slowVersion=view.renderChunkVersion(7,slowKey); const auto content=view.renderContentVersion();
    QThread::msleep(70);view.animTick();
    if(!require(view.renderChunkVersion(7,slowKey)==slowVersion&&view.renderContentVersion()==content,"Unused fast item invalidated a slow chunk"))return false;
    view.setFloor(6);view.placeItemAt(1,1,1000);view.setFloor(7);
    view.renderRequestChunk(6,0);
    if(!require(waitUntil([&]{if(view.renderChunkVersion(6,0)==MapView::kChunkPending)view.renderRequestChunk(6,0);return view.renderChunkVersion(6,0)!=MapView::kChunkPending;}),"Fast animation chunk did not build"))return false;
    const auto stationary=view.renderChunkVersion(7,slowKey);
    if(!require(waitUntil([&]{view.animTick();return view.renderChunkVersion(6,0)==MapView::kChunkPending;}),"Changed animation phase did not invalidate its chunk"))return false;
    return require(view.renderChunkVersion(7,slowKey)==stationary,"Fast animation invalidated an unrelated slow chunk");
}

bool atlasBudget(const QTemporaryDir &directory)
{
    constexpr int spritesPerMap = 33000;
    QByteArray dat;
    appendU32(dat, 0x12345678);
    appendU16(dat, 101);
    dat.append(QByteArray(6, '\0'));
    for (int item = 0; item < 2; ++item) {
        dat.append(static_cast<char>(0xff));
        dat.append(QByteArray(3, '\1')); // Width, height, layers.
        dat.append(static_cast<char>(220));
        dat.append(static_cast<char>(150));
        dat.append(QByteArray(2, '\1')); // Pattern Z, frames.
        for (int sprite = 1; sprite <= spritesPerMap; ++sprite)
            appendU32(dat, item * spritesPerMap + sprite);
    }
    QByteArray spr;
    appendU32(spr, 0x12345678);
    appendU32(spr, 2 * spritesPerMap);
    for (int sprite = 0; sprite < 2 * spritesPerMap; ++sprite)
        appendU32(spr, 8 + 2 * spritesPerMap * 4);
    spr.append(QByteArray(3, '\0'));
    appendU16(spr, 7);
    appendU16(spr, 0);
    appendU16(spr, 1);
    spr.append(QByteArray(3, '\x40'));
    QByteArray otb("OTBI");
    otb.append(static_cast<char>(0xfe));
    otb.append(QByteArray(5, '\0'));
    for (int item = 0; item < 2; ++item) {
        QByteArray node(5, '\0');
        node.append(static_cast<char>(0x10)); appendU16(node, 2); appendU16(node, 1000 + item);
        node.append(static_cast<char>(0x11)); appendU16(node, 2); appendU16(node, 100 + item);
        otb.append(static_cast<char>(0xfe));
        for (char byte : node) {
            if (static_cast<uchar>(byte) >= 0xfd) otb.append(static_cast<char>(0xfd));
            otb.append(byte);
        }
        otb.append(static_cast<char>(0xff));
    }
    otb.append(static_cast<char>(0xff));
    const QString base = directory.filePath(QStringLiteral("budget"));
    DatReader definitions; definitions.setClientVersion(960);
    SprReader decoder;
    OtbReader items;
    if (!require(writeFile(base + ".dat", dat) && writeFile(base + ".spr", spr)
                     && writeFile(base + ".otb", otb) && definitions.loadFile(base + ".dat")
                     && decoder.loadFile(base + ".spr", 0, true, false) && items.loadFile(base + ".otb"),
                 "Could not create atlas budget fixtures")) return false;
    OtbmReader first, second;
    first.newMap(32, 32, 960, 3, 40); first.addItem(1, 1, 7, 1000);
    second.newMap(32, 32, 960, 3, 40); second.addItem(1, 1, 7, 1001);
    MapView view;
    view.setClientAtlasIdentity(QStringLiteral("budget-profile"));
    view.setOtb(&items); view.setDat(&definitions); view.setSpr(&decoder);
    view.setOtbm(&first);
    if (!require(waitUntil([&] { return !view.atlasBuilding(); })
                     && view.spriteCount() == spritesPerMap, "First budget atlas failed")) return false;
    view.setOtbm(&second);
    if (!require(waitUntil([&] { return !view.atlasBuilding(); })
                     && view.spriteCount() == spritesPerMap
                     && view.renderAtlasUpload(0, 0).image.sizeInBytes() <= 256LL * 1024 * 1024,
                 "Opening another map accumulated sprites beyond the atlas budget")) return false;
    view.setClientAtlasIdentity(QStringLiteral("replacement-profile"));
    return require(view.spriteCount() == 0, "Changing the client retained an incompatible atlas");
}
}

#include "map_house_tool_checks.h"
#include "map_zone_overlay_checks.h"
#include "map_hotkey_checks.h"
#include "map_context_brush_checks.h"
#include "map_raw_erase_checks.h"
#include "map_legacy_subtype_checks.h"
#include "map_hangable_checks.h"
#include "map_selection_delete_checks.h"
#include "map_selection_replace_checks.h"
#include "map_tile_metadata_checks.h"
#include "map_pixel_selection_checks.h"
#include "map_preview_renderer_checks.h"
#include "map_view_position_checks.h"
#include "map_goto_render_checks.h"
#include "map_item_location_checks.h"
#include "map_rubber_band_checks.h"

bool testCreatureDirections()
{
    QTemporaryDir directory;
    if (!require(directory.isValid(), "Could not create direction fixtures")) return false;
    for (bool canary : {false, true}) {
        for (bool npc : {false, true}) {
            OtbmReader map;
            if (!map.newMap(64, 64, canary ? 1511 : 860, 2, 22, canary ? 1 : 0)
                || !map.addItem(10, 10, 7, 100)
                || !map.setCreatureAt(10, 10, 7, npc ? "Guide" : "Rat", 60, npc))
                return false;
            MapView view;
            view.setOtbm(&map);
            view.setFloor(7);
            if (!view.setContextAt(10, 10, 7, 0)) return false;
            for (int direction = 0; direction < 4; ++direction) {
                const int previous = map.tileAt(10, 10, 7)->creature_direction;
                const int previousTime = map.tileAt(10, 10, 7)->creature_spawntime;
                if (!require(view.applyContextCreatureProperties(90 + direction, direction),
                             "Creature properties were not applied")) return false;
                if (!require(view.contextInfo().value("creatureDirection").toInt() == direction,
                             "Context direction did not update")) return false;
                view.undo();
                if (!require(map.tileAt(10, 10, 7)->creature_direction == previous
                             && map.tileAt(10, 10, 7)->creature_spawntime == previousTime,
                             "Undo did not restore direction and time together")) return false;
                view.redo();
                if (!require(view.applyContextCreatureProperties(90 + direction, (direction + 1) % 4)
                             && map.tileAt(10, 10, 7)->creature_direction == (direction + 1) % 4,
                             "Changing direction alone did not update the creature")) return false;
                view.undo();
                const QString path = directory.filePath("direction.otbm");
                OtbmReader reloaded;
                if (!require(map.saveFile(path) && reloaded.loadFile(path)
                             && reloaded.tileAt(10, 10, 7)->creature_direction == direction
                             && reloaded.tileAt(10, 10, 7)->creature_spawntime == 90 + direction
                             && reloaded.tileAt(10, 10, 7)->creature_is_npc == npc,
                             "Direction or spawn time changed after save and reload")) return false;
            }
            if (!require(!view.applyContextCreatureProperties(90, 4)
                         && !view.applyContextCreatureProperties(90, -2)
                         && view.setContextCreatureSpawntime(120)
                         && map.tileAt(10, 10, 7)->creature_direction == 3,
                         "Invalid direction was accepted or legacy time setter changed direction"))
                return false;
        }
    }
    return true;
}

int main(int argc, char **argv)
{
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
    QGuiApplication application(argc, argv);
    if (application.arguments().contains("--raw-erase-only")) return testRawSpriteErase() ? 0 : 1;
    if(application.arguments().contains("--raw-style-check"))return testRawStyle(application.arguments())?0:1;
    if(application.arguments().contains("--midhem-brush-check"))return testMidhemBrush(application.arguments())?0:1;
    if (application.arguments().contains("--brush-demo")) return testBrushDemo(application.arguments()) ? 0 : 1;
    if (application.arguments().contains("--preview-reference"))
        return testPreviewClientReference(application.arguments()) ? 0 : 1;
    QTemporaryDir settingsDirectory;
    if (!require(settingsDirectory.isValid(), "Could not isolate map view settings")) return 1;
    QCoreApplication::setOrganizationName(QStringLiteral("DME-Tests"));
    QCoreApplication::setApplicationName(QStringLiteral("MapView"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDirectory.path());
    if (application.arguments().contains("--creature-direction-only"))
        return testCreatureDirections() ? 0 : 1;
    if (application.arguments().contains("--goto-render-only"))
        return testGoToRendering() ? 0 : 1;
    if (application.arguments().contains(QStringLiteral("--rubber-band-only")))
        return testRubberBandRegions() ? 0 : 1;
    if (QCoreApplication::arguments().contains(QStringLiteral("--view-position-only"))) {
        QTemporaryDir directory;
        return require(directory.isValid(), "Could not create map view fixtures")
                   && testMapViewPositions(directory) ? 0 : 1;
    }
    if (QCoreApplication::arguments().contains(QStringLiteral("--item-locations-only"))
        || QCoreApplication::arguments().contains(QStringLiteral("--query-benchmark-only"))) {
        QTemporaryDir directory;
        OtbReader items;
        return require(directory.isValid() && writeAssets(directory)
                       && items.loadFile(directory.filePath("test.otb")),
                       "Could not create item search fixtures")
                   && (application.arguments().contains(QStringLiteral("--query-benchmark-only"))
                           ? benchmarkQuerySnapshot(items) : testItemLocations(items)) ? 0 : 1;
    }
    if (application.arguments().contains("--preview-motion-only")
        || application.arguments().contains("--preview-motion-gpu")) {
        QTemporaryDir fixtures;
        DatReader dat;
        dat.setClientVersion(860);
        SprReader spr;
        return require(fixtures.isValid() && writeAssets(fixtures)
                       && dat.loadFile(fixtures.filePath("test.dat"))
                       && spr.loadFile(fixtures.filePath("test.spr")),
                       "Could not load preview motion fixtures")
                   && testClientPreviewComposition(fixtures, dat, spr,
                       application.arguments().contains("--preview-motion-gpu")) ? 0 : 1;
    }
    {
        MapView lightView;
        std::vector<uint32_t> pixels;
        lightView.setLightAmbientColor(180); // Pure red in the Tibia palette.
        lightView.renderBuildPreviewLightGrid(7,7,0,0,1,1,0,0,7,128,pixels);
        if (!require(pixels.size() == 1 && pixels[0] == 0xff000080u,
                     "Ambient palette color must scale by the selected brightness")) return 1;
        lightView.setLightAmbientColor(215);
        lightView.renderBuildPreviewLightGrid(7,7,0,0,1,1,0,0,7,128,pixels);
        if (!require(pixels[0] == 0xff808080u,
                     "White ambient must preserve the previous grayscale lighting")) return 1;
    }

    if (!testMapHotkeys()) return 1;
    if (!testContextBrushes()) return 1;
    if (!testRawSpriteErase()) return 1;
    if (!testZoneOverlays() || !testNumberedZoneOverlays() || !testNumberedZoneBoundaries()) return 1;
    if (QCoreApplication::arguments().contains(QStringLiteral("--zone-overlay-only"))) return 0;
    QTemporaryDir directory(QDir(QDir::currentPath()).filePath(
        QStringLiteral("creature-refresh-fixtures-XXXXXX")));
    QDir().mkpath(dmeDataDir());
    QTemporaryDir profileDirectory(QDir(dmeDataDir()).filePath(
        QStringLiteral("creature-refresh-test-XXXXXX")));
    if (!require(directory.isValid() && profileDirectory.isValid() && writeAssets(directory),
                 "Could not create creature refresh fixtures")) return 1;
    if (!testHouseTools(directory)) return 1;
    if (!testLegacySubtypeBackgroundLoad(directory)) return 1;
    if (!testHangableRendering(directory)) return 1;

    DatReader dat;
    dat.setClientVersion(860);
    OtbReader otb;
    SprReader spr;
    if (!require(dat.loadFile(directory.filePath(QStringLiteral("test.dat")))
                     && otb.loadFile(directory.filePath(QStringLiteral("test.otb")))
                     && spr.loadFile(directory.filePath(QStringLiteral("test.spr"))),
                 "Could not load creature refresh assets")) return 1;

    if(application.arguments().contains("--generation-only"))return testGenerationTransaction(otb,dat,spr,directory.path())?0:1;
    if (!animationDependencies(directory,otb,spr)) return 1;
    if (!testSelectionDelete(otb, dat, spr)) return 1;
    if (!testSpawnMarksPerFloor(otb, dat, spr)) return 1;
    if (!testHistoryKeepsMarksAndLight(otb, dat, spr)) return 1;
    if (!testSelectionReplace(otb, dat, spr)) return 1;
    if (!testTileHouseAndFlags(otb, dat, spr) || !testCutRefreshesHouseAndFlags(otb, dat, spr)
        || !testNpcAreaRemoval(otb, dat, spr) || !testLargeSpawnRadius(otb, dat, spr)
        || !testTouchpadZoom(otb, dat, spr))
        return 1;
    if (!testPixelSelection(otb, dat, spr)) return 1;
    if (!testClientPreviewComposition(directory, dat, spr)) return 1;
    if (!testPreviewWalkAnimation(directory, dat, spr)) return 1;

    const QString profile = QFileInfo(profileDirectory.path()).fileName();
    if (!testLuaPatch(otb,dat,spr,directory.path())) return 1;
    if (!testGeneratedItemsMatchBrush(otb, dat, spr, directory.path())) return 1;
    if (!testGenerationTransaction(otb,dat,spr,directory.path())) return 1;
    CreatureStore creatures;
    creatures.loadForDir(profile);
    if (!require(creatures.saveCreature({}, false, QStringLiteral("Rat"), false, 1, 0, 0, 0, 0, 0)
                     && creatures.saveCreature({}, false, QStringLiteral("Alice"), true, 1, 0, 0, 0, 0, 0),
                 "Could not create initial creature definitions")) return 1;
    if (!testNpcBrushArea(otb, dat, spr, creatures)) return 1;
    OtbmReader map;
    if (!require(map.newMap(64, 64, 860, 2, 22)
                     && map.placeItem(1, 1, 7, 1000, 0, false, true)
                     && map.placeItem(2, 1, 7, 1000, 0, false, true)
                     && map.setCreatureAt(1, 1, 7, QStringLiteral("Rat"), 60, false)
                     && map.setCreatureAt(2, 1, 7, QStringLiteral("Alice"), 60, true),
                 "Could not place test creatures")) return 1;

    MapView view;
    view.setClientAtlasIdentity(QStringLiteral("fixture-profile"));
    view.setOtb(&otb);
    view.setDat(&dat);
    view.setSpr(&spr);
    view.setCreatureStore(&creatures);
    view.setOtbm(&map);
    if (!testPreviewNameColours(view, 1, 2, QStringLiteral("Rat"), QStringLiteral("Alice"))) return 1;
    view.setTileSize(48);
    view.setShowAnimations(true);
    if (!expectOutfits(view, red, red)) return 1;
    {
        IngamePreviewScene previewStyle;
        const auto hasNameColor = [](const QVariantMap &bitmap, QColor expected) {
            const auto url = bitmap.value("nameSource").toString().toLatin1();
            const auto image = QImage::fromData(QByteArray::fromBase64(url.mid(url.indexOf(',') + 1)));
            for (int y = 0; y < image.height(); ++y)
                for (int x = 0; x < image.width(); ++x)
                    if (image.pixelColor(x, y) == expected) return true;
            return false;
        };
        const auto monster = previewStyle.nameBitmap(QStringLiteral("Guide"), false);
        const auto npc = previewStyle.nameBitmap(QStringLiteral("Guide"), true);
        if (!require(hasNameColor(monster, QColor(0, 192, 0))
                     && hasNameColor(npc, QColor(102, 204, 255))
                     && monster.value("nameSource") != npc.value("nameSource")
                     && previewStyle.nameBitmap(QStringLiteral("Guide"), false) == monster
                     && previewStyle.nameBitmap(QStringLiteral("Guide"), true) == npc,
                     "NPC and monster name colors or separate bitmap caches are incorrect")) return 1;
        const auto labels = view.previewMonsterLabels(1, 1, 7, 15, 11);
        if (!require(labels.size() == 2, "Editor creature labels were not generated")) return 1;
        for (const auto &entry : labels) {
            const auto information = entry.toMap();
            const auto expected = previewStyle.nameBitmap(information.value("name").toString(),
                                                          information.value("npc").toBool());
            if (!require(information.value("nameSource") == expected.value("nameSource")
                         && information.value("nameWidth") == expected.value("nameWidth")
                         && information.value("nameWidth").toInt() > 0,
                         "Editor monster/NPC names differ from the in-game preview font")) return 1;
        }
    }

    const quint64 stationaryContent = view.renderContentVersion();
    if (!require(waitUntil([&] { view.animTick(); return view.renderContentVersion() != stationaryContent; }),
                 "Stationary preview content did not refresh on item animation")) return 1;
    const quint64 tickContent = view.renderContentVersion();
    view.animTick();
    if (!require(view.renderContentVersion() == tickContent,
                 "A second preview timer advanced the same animation phase twice")) return 1;

    {
        ItemsXmlReader transitionItems;
        QFile xmlFile(directory.filePath("transitions.xml"));
        if (!xmlFile.open(QIODevice::WriteOnly)) return 1;
        xmlFile.write(R"(<items><item id="1000"><attribute key="floorchange" value="east"/></item><item id="1003" name="ladder"><attribute key="floorchange" value="north"/></item><item id="1004" name="ladder"/></items>)");
        xmlFile.close();
        if (!transitionItems.loadFile(xmlFile.fileName())) return 1;
        otb.setItemsXml(&transitionItems);
        ClientItem animatedItem;
        animatedItem.frames = 3;
        if (!require(animatedItem.animationFrameAt(499) == 0
                     && animatedItem.animationFrameAt(500) == 1
                     && animatedItem.animationFrameAt(1500) == 0,
                     "Legacy item animation did not use 500 ms frames")) return 1;
        animatedItem.frame_durations = {100, 200, 300};
        if (!require(animatedItem.animationFrameAt(99) == 0
                     && animatedItem.animationFrameAt(100) == 1
                     && animatedItem.animationFrameAt(299) == 1
                     && animatedItem.animationFrameAt(300) == 2
                     && animatedItem.animationFrameAt(600) == 0,
                     "DAT item animation ignored individual frame durations")) return 1;
        OtbmReader transitions;
        transitions.newMap(64, 64, 860, 2, 22);
        transitions.placeItem(10, 10, 7, 1001, 0, false, true);
        transitions.placeItem(10, 9, 6, 1002, 0, false, true);
        transitions.placeItem(10, 11, 7, 1000, 0, false, true);
        transitions.placeItem(20, 20, 7, 1003, 0, false, true);
        transitions.placeItem(20, 19, 6, 1000, 0, false, true);
        transitions.placeItem(15, 15, 7, 1000, 0, false, true);
        transitions.placeItem(16, 15, 6, 1001, 0, false, true);
        MapView transitionView;
        transitionView.setOtb(&otb);
        transitionView.setDat(&dat);
        transitionView.setOtbm(&transitions);
        if (!require(transitionView.previewStepAt(14, 15, 7, 1, 0) == QVector3D(16, 15, 6),
                     "XML-only stairs did not resolve a floor change")) return 1;
        if (!require(transitionView.previewTransitionAt(10, 10, 7) == QVector3D(10, 9, 6),
                     "North stairs did not lead upstairs")) return 1;
        transitions.placeItem(9, 10, 7, 1000, 0, false, true);
        if (!require(transitionView.previewStepAt(9, 10, 7, 1, 0) == QVector3D(10, 9, 6),
                     "Walk did not resolve stairs from a normal tile")) return 1;
        if (!require(transitionView.previewStepAt(9, 10, 7, 0, -1).z() < 0,
                     "Walk accepted a missing tile without a valid floor transition")) return 1;
        transitions.placeItem(40, 40, 7, 1000, 0, false, true);
        transitions.placeItem(41, 40, 6, 1000, 0, false, true);
        for (int i = 0; i < 2; ++i) transitions.addItem(40, 40, 7, 5710);
        if (!require(transitionView.previewStepAt(40, 40, 7, 1, 0).z() < 0,
                     "Two elevated objects incorrectly allowed a climb")) return 1;
        transitions.addItem(40, 40, 7, 5710);
        if (!require(transitionView.previewStepAt(40, 40, 7, 1, 0) == QVector3D(41, 40, 6),
                     "Three elevated objects did not allow climbing upstairs")) return 1;
        transitions.placeItem(50, 50, 8, 1000, 0, false, true);
        for (int i = 0; i < 3; ++i) transitions.addItem(50, 50, 8, 5710);
        if (!require(transitionView.previewStepAt(49, 50, 7, 1, 0) == QVector3D(50, 50, 8),
                     "Elevated lower tile did not allow descending")) return 1;
        if (!require(transitionView.previewStepDurationAt(9, 10, 7, 200) == 750
                     && transitionView.previewStepDurationAt(9, 10, 7, 200, true) == 2250,
                     "OTClient classic step timing or diagonal multiplier differs")) return 1;
        transitions.placeItem(5, 5, 7, 1000, 0, false, true);
        transitions.placeItem(6, 5, 7, 1000, 0, false, true);
        transitions.placeItem(5, 6, 7, 1000, 0, false, true);
        transitions.placeItem(6, 6, 7, 1000, 0, false, true);
        if (!require(transitionView.previewStepAt(5, 5, 7, 1, 1) == QVector3D(6, 6, 7),
                     "Diagonal walking did not resolve an open target")) return 1;
        IngamePreviewController walker;
        walker.setSource(&transitionView);
        walker.setSpeed(2000);
        walker.setPosition(5, 5, 7);
        if (!require(walker.walk(1, 0) && walker.x() == 6 && walker.walking(),
                     "Offline prewalk did not update logical position")) return 1;
        walker.walk(0, 1);
        walker.clearQueuedWalk();
        if (!require(waitUntil([&] { return !walker.walking(); })
                     && walker.x() == 6 && walker.y() == 5 && walker.visualX() == 6,
                     "Releasing movement did not clear queued steps")) return 1;
        // Down stairs reverse the directional flag on the landing below.
        transitions.placeItem(10, 9, 7, 1001, 0, false, true);
        if (!require(transitionView.previewTransitionAt(10, 9, 6) == QVector3D(10, 10, 7),
                     "Down stairs did not reverse the lower floor direction")) return 1;
        if (!require(transitionView.previewTransitionAt(20, 20, 7).z() < 0
                     && transitionView.previewTransitionAt(20, 20, 7, true) == QVector3D(20, 19, 6),
                     "Usable transition must require explicit use")) return 1;
        walker.setPosition(18, 20, 7);
        if (!require(!walker.useTransitionAt(20, 20), "Remote ladder use was accepted")) return 1;
        walker.setPosition(19, 20, 7);
        if (!require(!walker.useTransitionAt(19, 19) && walker.useTransitionAt(20, 20)
                     && walker.x() == 20 && walker.y() == 19 && walker.z() == 6,
                     "Mouse use did not target only the adjacent clicked ladder")) return 1;
        transitions.placeItem(25, 25, 7, 1004, 0, false, true);
        transitions.placeItem(25, 26, 6, 1001, 0, false, true);
        transitions.placeItem(24, 25, 7, 1001, 0, false, true);
        walker.setPosition(24, 25, 7);
        if (!require(transitionView.previewTransitionAt(25, 25, 7).z() < 0
                     && walker.useTransitionAt(25, 25) && walker.y() == 26 && walker.z() == 6,
                     "Scripted ladder without floor-change flags did not require mouse use")) return 1;
        transitions.placeItem(30, 30, 7, 1003, 0, false, true);
        if (!require(transitionView.previewTransitionAt(30, 30, 7, true).z() < 0,
                     "Transition accepted a missing landing")) return 1;
        otb.setItemsXml(nullptr);
    }
    if (!require(map.setTopItemActionId(1, 1, 7, 1234), "Could not prepare zoomed-out tooltip")) return 1;
    const int tooltipTileSize = view.tileSize();
    view.setWidth(320); view.setHeight(320);
    for (int size : {1, 4, 8, 11, 12, 32}) {
        view.setTileSize(size);
        bool foundTooltip = false;
        for (const auto &entry : view.mapOverlayData(true, false, false, false)) {
            const auto tooltip = entry.toMap();
            if (tooltip.value("kind").toString() == "tooltip"
                && tooltip.value("text").toString().contains("aid: 1234")) foundTooltip = true;
        }
        if (!require(foundTooltip, "Item tooltip disappeared at a small zoom level")) return 1;
    }
    view.setTileSize(tooltipTileSize);
    const double originX = view.renderOriginX();
    const double originY = view.renderOriginY();

    const int originalCacheVersion = view.renderChunkCacheResetVersion();
    // Updating existing rows must refresh immediately; new sprites may be
    // queued behind a previous creature's atlas job.
    if (!require(creatures.saveCreature(QStringLiteral("Rat"), false, QStringLiteral("Rat"),
                                       false, 2, 0, 0, 0, 0, 0)
                     && creatures.saveCreature(QStringLiteral("Alice"), true, QStringLiteral("Alice"),
                                                true, 0, 5710, 0, 0, 0, 0)
                     && view.renderChunkCacheResetVersion() > originalCacheVersion,
                 "Saving outfits did not invalidate cached map creatures")
        || !expectOutfits(view, green, blue)) return 1;

    if (!require(creatures.saveCreature(QStringLiteral("Rat"), false, QStringLiteral("Rat"),
                                       false, 1, 0, 0, 0, 0, 0) && !view.atlasBuilding(),
                 "An already loaded outfit unnecessarily rebuilt the atlas")
        || !expectOutfits(view, red, blue)) return 1;

    const QString server = directory.filePath(QStringLiteral("server"));
    QDir().mkpath(server + QStringLiteral("/data/monster"));
    QDir().mkpath(server + QStringLiteral("/data/npc"));
    if (!require(writeFile(server + QStringLiteral("/data/monster/rat.xml"),
                           "<monster name=\"Rat\"><look type=\"3\"/></monster>")
                     && writeFile(server + QStringLiteral("/data/npc/alice.xml"),
                                  "<npc name=\"Alice\"><look type=\"2\"/></npc>")
                     && creatures.importOtDirectory(server).value(QStringLiteral("success")).toBool()
                     && creatures.count() == 2,
                 "Could not reimport updated server creatures")
        || !expectOutfits(view, blue, green)) return 1;

    if (!require(creatures.loadForDir(profile), "Could not reload creature definitions")
        || !expectOutfits(view, blue, green)) return 1;
    if (!require(creatures.removeCreature(QStringLiteral("Alice"), true), "Could not remove test NPC")
        || !expectOutfits(view, blue, {})) return 1;
    if (!require(view.renderOriginX() == originX && view.renderOriginY() == originY
                     && view.tileSize() == 48 && view.floor() == 7 && map.tileCount() == 2
                     && map.tileAt(1, 1, 7)->creature_name == QStringLiteral("Rat")
                     && map.tileAt(2, 1, 7)->creature_name == QStringLiteral("Alice"),
                 "Creature refresh changed the map or its viewport")) return 1;

    auto replacement = std::make_unique<CreatureStore>();
    replacement->loadForDir(profile);
    view.setCreatureStore(replacement.get());
    if (!expectOutfits(view, blue, {})) return 1;
    const quint64 version = view.renderContentVersion();
    if (!require(creatures.saveCreature(QStringLiteral("Rat"), false, QStringLiteral("Rat"),
                                       false, 2, 0, 0, 0, 0, 0)
                     && view.renderContentVersion() == version,
                 "The map remained connected to its previous creature store")) return 1;
    replacement.reset();
    if (!expectOutfits(view, {}, {})) return 1;
    const int reusedSpriteCount = view.spriteCount();
    const int reusedAtlasGeneration = view.renderAtlasGeneration();
    OtbmReader emptyDocument;
    view.setOtbm(&emptyDocument);
    view.setOtbm(&map);
    if (!require(!view.atlasBuilding() && view.spriteCount() == reusedSpriteCount
                     && view.renderAtlasGeneration() == reusedAtlasGeneration,
                 "Switching documents discarded a compatible atlas")) return 1;

    view.setSize({0, 0});
    view.centerOnContent();
    if (!require(view.renderOriginX() == 2 && view.renderOriginY() == 1.5,
                 "Prebuilt floor bounds produced a wrong center")) return 1;
    view.placeItemAt(20, 30, 1000);
    view.centerOnContent();
    if (!require(view.renderOriginX() == 11 && view.renderOriginY() == 16,
                 "Adding a tile did not extend cached floor bounds")) return 1;
    view.undo();
    view.centerOnContent();
    if (!require(view.renderOriginX() == 2 && view.renderOriginY() == 1.5,
                 "Undo did not invalidate the removed tile's floor bounds")) return 1;
    view.redo();
    view.centerOnContent();
    if (!require(view.renderOriginX() == 11 && view.renderOriginY() == 16,
                 "Redo did not refresh structural floor bounds")) return 1;

    view.awaitInitialView();
    const quint64 obsoleteToken = view.initialViewToken();
    view.setOtbm(&emptyDocument);
    view.completeInitialView(obsoleteToken);
    if (!require(view.initialViewToken() == 0,
                 "Closing a document retained initial view readiness")) return 1;
    const QString cancelledPath = directory.filePath(QStringLiteral("cancelled.otbm"));
    if (!require(map.saveFile(cancelledPath), "Could not save cancellation fixture")) return 1;
    OtbmReader interrupted;
    view.setOtbm(&interrupted);
    if (!require(view.loadMap(cancelledPath), "Could not start cancellable load")) return 1;
    view.setOtbm(&emptyDocument);
    if (!require(!interrupted.isLoading() && view.initialViewToken() == 0,
                 "Switching documents left the cancelled reader stuck loading")) return 1;
    if (!atlasBudget(directory)) return 1;
    qInfo() << "Creature map refresh checks passed";
    return 0;
}
