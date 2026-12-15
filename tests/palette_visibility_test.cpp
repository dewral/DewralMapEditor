#include "datreader.h"
#include "brushstore.h"
#include "otbreader.h"
#include "itemsxmlreader.h"
#include "palettefilter.h"
#include "tilesetstore.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include "sprreader.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <thread>
#include <atomic>

namespace {

void appendU16(QByteArray &data, quint16 value)
{
    data.append(static_cast<char>(value & 0xff));
    data.append(static_cast<char>((value >> 8) & 0xff));
}

void appendU32(QByteArray &data, quint32 value)
{
    appendU16(data, value & 0xffff);
    appendU16(data, value >> 16);
}

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

bool require(bool condition, const char *message)
{
    if (!condition) qCritical().noquote() << message;
    return condition;
}

QByteArray spriteFile()
{
    // Missing offset, empty run, transparent color, opaque black, very dark art.
    QVector<QByteArray> records(5);
    for (int i = 1; i < records.size(); ++i) {
        QByteArray pixels;
        appendU16(pixels, 0);
        appendU16(pixels, i == 1 ? 0 : 1);
        if (i != 1) {
            pixels.append(static_cast<char>(i == 2 ? 200 : (i == 4 ? 1 : 0)));
            pixels.append('\0');
            pixels.append('\0');
            pixels.append(static_cast<char>(i == 2 ? 0 : 255));
        }
        records[i] = QByteArray(3, '\0');
        appendU16(records[i], static_cast<quint16>(pixels.size()));
        records[i].append(pixels);
    }
    QByteArray data;
    appendU32(data, 0x12345678);
    appendU16(data, static_cast<quint16>(records.size()));
    quint32 offset = 6 + static_cast<quint32>(records.size()) * 4;
    for (const auto &record : records) {
        appendU32(data, record.isEmpty() ? 0 : offset);
        offset += static_cast<quint32>(record.size());
    }
    for (const auto &record : records) data.append(record);
    return data;
}

QByteArray datFile(int additionalItems = 0)
{
    const QVector<QVector<quint16>> sprites = {{0}, {1}, {2}, {3}, {4}, {5}, {0, 5}, {0, 5}, {999}};
    QByteArray data;
    appendU32(data, 0x12345678);
    appendU16(data, static_cast<quint16>(108 + additionalItems));
    data.append(QByteArray(6, '\0')); // No outfits, effects or missiles.
    for (int i = 0; i < sprites.size(); ++i) {
        data.append(static_cast<char>(0xff)); // End of flags.
        data.append(static_cast<char>(i == 6 ? 2 : 1)); // Width.
        data.append('\1'); // Height.
        if (i == 6) data.append(static_cast<char>(32));
        data.append(static_cast<char>(i == 7 ? 2 : 1)); // Layers.
        data.append(QByteArray(4, '\1')); // Patterns and frames.
        for (quint16 sprite : sprites[i]) appendU16(data, sprite);
    }
    for (int i = 0; i < additionalItems; ++i) {
        data.append(static_cast<char>(0xff));
        data.append(QByteArray(7, '\1')); // One tile, layer, pattern and frame.
        appendU16(data, 5);
    }
    return data;
}

QByteArray otbFile(int firstServerId = 1000, int itemCount = 9)
{
    QByteArray data("OTBI");
    data.append(static_cast<char>(0xfe));
    data.append(QByteArray(5, '\0')); // Root type and flags.
    for (int cid = 100; cid < 100 + itemCount; ++cid) {
        QByteArray item(5, '\0'); // Item group and flags.
        item.append(static_cast<char>(0x10));
        appendU16(item, 2);
        appendU16(item, static_cast<quint16>(firstServerId + cid - 100));
        item.append(static_cast<char>(0x11));
        appendU16(item, 2);
        appendU16(item, static_cast<quint16>(cid));
        const QByteArray name = cid == 101 ? QByteArray("stone")
                : cid == 105 ? QByteArray("torch")
                : cid == 108 ? QByteArray("  ") : QByteArray();
        if (!name.isEmpty()) {
            item.append(static_cast<char>(0x12)); // Item name.
            appendU16(item, static_cast<quint16>(name.size()));
            item.append(name);
        }
        data.append(static_cast<char>(0xfe));
        for (char byte : item) {
            if (static_cast<uchar>(byte) >= 0xfd) data.append(static_cast<char>(0xfd));
            data.append(byte);
        }
        data.append(static_cast<char>(0xff));
    }
    data.append(static_cast<char>(0xff));
    return data;
}

}

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    QTemporaryDir directory;
    if (!require(directory.isValid(), "Could not create fixture directory")) return 1;
    const QString sprPath = directory.filePath(QStringLiteral("test.spr"));
    const QString datPath = directory.filePath(QStringLiteral("test.dat"));
    const QString otbPath = directory.filePath(QStringLiteral("test.otb"));
    if (!require(writeFile(sprPath, spriteFile()) && writeFile(datPath, datFile())
                     && writeFile(otbPath, otbFile()), "Could not write fixtures")) return 1;

    DatReader dat;
    dat.setClientVersion(860);
    SprReader spr;
    OtbReader otb;
    ItemsXmlReader itemsXml;
    otb.setDatReader(&dat);
    otb.setItemsXml(&itemsXml);
    if (!require(dat.loadFile(datPath) && spr.loadFile(sprPath, 0, false, true)
                     && otb.loadFile(otbPath), "Could not load fixtures")) return 1;

    const QString tilesetPath = directory.filePath(QStringLiteral("tilesets.json"));
    if (!require(writeFile(tilesetPath, R"({
                     "raw":{"Walls":[1001],"Others":[1001,1002]},
                     "terrain":{"Nature":[{"id":1007,"brush":"sea","kind":"ground"},
                                         1005,{"id":1007,"brush":"walkable sea","kind":"ground"}]}
                 })"),
                 "Could not write RAW category fixture")) return 1;
    TilesetStore tilesets;
    tilesets.setItemSource(&otb);
    if (!require(tilesets.loadForDir(directory.path()), "Could not load RAW category fixture")) return 1;
    const QVariantList allIds{1000, 1001, 1002, 1003, 1004, 1005, 1006, 1007, 1008};
    if (!require(tilesets.namesFor("raw").last() == "Others"
                 && tilesets.itemsFor("raw", "Others") == allIds
                 && tilesets.itemsFor("raw", "Walls") == QVariantList{1001}
                 && tilesets.tilesetForItem("raw", 1001) == "Walls"
                 && tilesets.tilesetForItem("raw", 1002) == "Others",
                 "RAW Others must include every loaded ID while retaining named RAW categories")) return 1;
    if (!require(tilesets.addItem("raw", "Walls", 1002)
                 && tilesets.itemsFor("raw", "Others") == allIds
                 && tilesets.itemsFor("raw", "Walls").contains(1002)
                 && tilesets.removeItem("raw", "Walls", 1002)
                 && tilesets.itemsFor("raw", "Others") == allIds
                 && !tilesets.itemsFor("raw", "Walls").contains(1002)
                 && !tilesets.deleteTileset("raw", "Others"),
                 "RAW Others must retain every item after named category edits and remain generated")) return 1;
    {
        QFile file(tilesetPath);
        if (!require(file.open(QIODevice::ReadOnly), "Could not read saved RAW definitions")) return 1;
        const auto saved = QJsonDocument::fromJson(file.readAll()).object()["raw"].toObject()["Others"].toArray();
        if (!require(saved.size() == 2, "Generated RAW Others must not overwrite saved definitions")) return 1;
    }
    PaletteFilter orderedBrushes;
    orderedBrushes.setSourceModel(&otb);
    orderedBrushes.setOrderedIds(tilesets.entriesFor("terrain", "Nature"));
    if (!require(orderedBrushes.rowCount() == 3 && orderedBrushes.serverIdAtRow(1) == 1005
                 && orderedBrushes.rowForServerId(1007, "sea") == 0
                 && orderedBrushes.rowForServerId(1007, "walkable sea") == 2
                 && tilesets.itemsFor("terrain", "Nature") == QVariantList{1007, 1005},
                 "Ordered palettes must distinguish brushes sharing a preview ID")) return 1;
    orderedBrushes.setSearchText("walkable");
    if (!require(orderedBrushes.rowCount() == 1
                 && orderedBrushes.rowForServerId(1007, "walkable sea") == 0,
                 "A named brush must be searchable independently of its preview ID")) return 1;

    TilesetStore fallbackTilesets;
    if (!require(fallbackTilesets.loadForDir(directory.path())
                 && fallbackTilesets.entriesFor("terrain", "Nature") == tilesets.entriesFor("terrain", "Nature")
                     && fallbackTilesets.itemsFor("raw", "Others") == QVariantList{1001, 1002},
                 "Saved RAW Others must retain categorized IDs when no item source is attached")) return 1;

    int collectionChanges = 0;
    QObject::connect(&tilesets, &TilesetStore::tilesetsChanged, [&] { ++collectionChanges; });
    if (!require(tilesets.newTileset("collection", "  Cave  ", {1001, 1000, 1001, 0, -1})
                 && tilesets.itemsFor("collection", "Cave") == QVariantList{1001, 1000}
                 && collectionChanges == 1,
                 "Collection creation must save unique positive item IDs in one change")) return 1;
    if (!require(!tilesets.newTileset("collection", "Cave", {1002})
                 && tilesets.itemsFor("collection", "Cave") == QVariantList{1001, 1000}
                 && collectionChanges == 1,
                 "Duplicate collection names must preserve existing items")) return 1;
    TilesetStore savedCollections;
    if (!require(savedCollections.loadForDir(directory.path())
                 && savedCollections.itemsFor("collection", "Cave") == QVariantList{1001, 1000}
                 && savedCollections.removeItem("collection", "Cave", 1001)
                 && savedCollections.loadForDir(directory.path())
                 && savedCollections.itemsFor("collection", "Cave") == QVariantList{1000},
                 "Collections and individual removals must persist across reloads")) return 1;
    if (!require(savedCollections.newMonsterCollection("  Hunts  ", "Rat")
                 && !savedCollections.newMonsterCollection("Cave", "Orc")
                 && !savedCollections.addMonsterToCollection("Absent", "Rat")
                 && savedCollections.addMonsterToCollection("Cave", "Dragon")
                 && savedCollections.addMonsterToCollection("Cave", "dragon")
                 && savedCollections.renameTileset("collection", "Cave", "Dragon Cave")
                 && savedCollections.loadForDir(directory.path())
                 && savedCollections.itemsFor("collection", "Dragon Cave") == QVariantList{1000}
                 && savedCollections.monstersFor("Dragon Cave") == QStringList{"Dragon"}
                 && savedCollections.itemsFor("collection", "Hunts").isEmpty()
                 && savedCollections.monstersFor("Hunts") == QStringList{"Rat"},
                 "Monster-only and mixed collections must save without duplicate monsters")) return 1;
    if (!require(savedCollections.removeMonsterFromCollection("Dragon Cave", "Dragon")
                 && savedCollections.deleteTileset("collection", "Hunts")
                 && savedCollections.newTileset("collection", "Hunts")
                 && savedCollections.loadForDir(directory.path())
                 && savedCollections.itemsFor("collection", "Dragon Cave") == QVariantList{1000}
                 && savedCollections.monstersFor("Dragon Cave").isEmpty()
                 && savedCollections.monstersFor("Hunts").isEmpty(),
                 "Removing a monster or deleting a collection must clear its saved membership")) return 1;
    tilesets.loadForDir(directory.path());
    QTemporaryDir blockedProfile;
    TilesetStore blockedCollections;
    blockedCollections.loadForDir(blockedProfile.path());
    QDir().mkpath(blockedProfile.filePath("tilesets.json"));
    if (!require(!blockedCollections.newTileset("collection", "Unsaved", {1001})
                 && !blockedCollections.newMonsterCollection("Unsaved", "Rat")
                 && blockedCollections.namesFor("collection").isEmpty()
                 && blockedCollections.itemsFor("collection", "Unsaved").isEmpty()
                 && blockedCollections.monstersFor("Unsaved").isEmpty(),
                 "Failed saves must not leave a partial collection")) return 1;

    const QString furnitureOtbPath = directory.filePath(QStringLiteral("furniture.otb"));
    OtbReader furnitureOtb;
    if (!require(writeFile(furnitureOtbPath, otbFile(13164, 3))
                     && furnitureOtb.loadFile(furnitureOtbPath)
                     && tilesets.addItem("raw", "Furniture", 13165),
                 "Could not load categorized furniture fixture")) return 1;
    tilesets.setItemSource(&furnitureOtb);
    PaletteFilter allRawFilter;
    allRawFilter.setSourceModel(&furnitureOtb);
    allRawFilter.setIds(tilesets.itemsFor("raw", "Others"));
    if (!require(allRawFilter.rowCount() == 3 && allRawFilter.serverIdAtRow(0) == 13164
                     && allRawFilter.serverIdAtRow(1) == 13165
                     && allRawFilter.serverIdAtRow(2) == 13166
                     && tilesets.tilesetForItem("raw", 13165) == "Furniture",
                 "RAW Others must display server ID 13165 after 13164 even when assigned to Furniture")) return 1;
    tilesets.setItemSource(&otb);
    if (!require(tilesets.itemsFor("raw", "Others") == allIds,
                 "Changing item sources must replace the complete RAW Others catalogue")) return 1;

    const QString offsetOtbPath = directory.filePath(QStringLiteral("offset.otb"));
    OtbReader offsetOtb;
    if (!require(writeFile(offsetOtbPath, otbFile(11857, 53))
                     && offsetOtb.loadFile(offsetOtbPath),
                 "Could not load offset range fixture")) return 1;
    PaletteFilter offsetFilter;
    offsetFilter.setSourceModel(&offsetOtb);
    offsetFilter.setSearchText(QStringLiteral("11858+50"));
    if (!require(offsetFilter.rowCount() == 51,
                 "Offset search must include the starting ID and the next 50 IDs")) return 1;
    for (int row = 0; row < offsetFilter.rowCount(); ++row) {
        if (!require(offsetFilter.serverIdAtRow(row) == 11858 + row,
                     "Offset search must include both endpoints and exclude neighboring IDs")) return 1;
    }
    offsetFilter.setIds({11858, 11860, 11908, 11909});
    if (!require(offsetFilter.rowCount() == 3 && offsetFilter.serverIdAtRow(2) == 11908,
                 "Offset search must filter by ID bounds even when category IDs have gaps")) return 1;

    PaletteFilter filter;
    filter.setSourceModel(&otb);
    filter.setSprReader(&spr);
    if (!require(filter.rowCount() == 9, "Disabled filter must retain every item")) return 1;
    filter.setHideInvisibleSprites(true);
    if (!require(spr.preloadItemImageSources(&dat) == 9 && filter.rowCount() == 3,
                 "Preloading must refresh the filter and retain only visible thumbnails")) return 1;
    if (!require(spr.thumbnailCacheBytes() > 0,
                 "Visibility preparation must retain composed thumbnails")) return 1;
    const qsizetype preparedBytes = spr.thumbnailCacheBytes();
    const int firstRevision = spr.itemImagesRevision();
    QImage firstRequest, duplicateRequest;
    std::thread requestA([&] { firstRequest = spr.preloadedItemImage(105, firstRevision); });
    std::thread requestB([&] { duplicateRequest = spr.preloadedItemImage(105, firstRevision); });
    requestA.join(); requestB.join();
    if (!require(!firstRequest.isNull() && firstRequest == duplicateRequest
                     && spr.thumbnailCacheBytes() == preparedBytes && firstRequest.cacheKey() == duplicateRequest.cacheKey(),
                 "Concurrent thumbnail requests must share a single cached image")) return 1;
    for (int cid = 100; cid <= 108; ++cid) {
        const bool visible = cid >= 105 && cid <= 107;
        if (!require(spr.itemHasVisibleSprite(cid) == visible,
                     "Incorrect classification of empty, black, dark, layered or multi-tile sprite")) return 1;
        if (!require((filter.rowForServerId(cid + 900) >= 0) == visible,
                     "Filtered item lookup is inconsistent")) return 1;
    }

    filter.setOrderedIds({1007, 1000, 1005});
    if (!require(filter.rowCount() == 2 && filter.serverIdAtRow(0) == 1007
                     && filter.serverIdAtRow(1) == 1005,
                 "Hiding blanks must preserve recent/favorite order")) return 1;
    filter.setHideInvisibleSprites(false);
    if (!require(filter.rowCount() == 3 && filter.serverIdAtRow(1) == 1000,
                 "Turning the filter off must restore hidden category items")) return 1;
    filter.setHideInvisibleSprites(true);
    filter.setMode(QStringLiteral("all"));
    if (!require(filter.rowCount() == 3 && filter.serverIdAtRow(0) == 1005,
                 "All Items must restore normal ordering after recent/favorite items")) return 1;
    filter.setIds({1000, 1005});
    if (!require(filter.rowCount() == 1 && filter.serverIdAtRow(0) == 1005,
                 "Category IDs and visibility must both be applied")) return 1;
    filter.setMode(QStringLiteral("all"));
    if (!require(filter.rowCount() == 3, "All Items must leave the category restriction")) return 1;
    filter.setSearchText(QStringLiteral("1005"));
    if (!require(filter.rowCount() == 1, "Visible sprites must remain searchable")) return 1;
    filter.setSearchText(QStringLiteral("1000"));
    if (!require(filter.rowCount() == 0, "Search must honor visibility")) return 1;
    filter.setHideInvisibleSprites(false);
    if (!require(filter.rowCount() == 1, "Hidden sprites must be searchable when filtering is off")) return 1;

    const struct {
        const char *search;
        QList<int> expectedIds;
    } searchCases[] = {
        {"1002-1006", {1002, 1003, 1004, 1005, 1006}},
        {" 1002 - 1006 ", {1002, 1003, 1004, 1005, 1006}},
        {"1006-1002", {1002, 1003, 1004, 1005, 1006}},
        {"1005-1005", {1005}},
        {"1008-2000", {1008}},
        {"0-1000", {1000}},
        {"12000-13000", {}},
        {"1002+4", {1002, 1003, 1004, 1005, 1006}},
        {" 1002 + 4 ", {1002, 1003, 1004, 1005, 1006}},
        {"1005+0", {1005}},
        {"1002+50", {1002, 1003, 1004, 1005, 1006, 1007, 1008}},
        {"1008+2000", {1008}},
        {"0+1000", {1000}},
        {"1002+2147482645", {1002, 1003, 1004, 1005, 1006, 1007, 1008}},
        {"1002+2147482646", {}},
        {"2147483647+1", {}},
        {"1002+99999999999999999999", {}},
        {"99999999999999999999+4", {}},
        {"1002+", {}},
        {"+4", {}},
        {"1002+-4", {}},
        {"1002+4+2", {}},
        {"1002+4-2", {}},
        {"1002-", {}},
        {"1002-1006-1008", {}},
        {"1002-99999999999999999999", {}},
        {"TORCH", {1005}},
        {"100", {1000, 1001, 1002, 1003, 1004, 1005, 1006, 1007, 1008}},
        {"", {1000, 1001, 1002, 1003, 1004, 1005, 1006, 1007, 1008}}
    };
    for (const auto &searchCase : searchCases) {
        filter.setSearchText(QString::fromLatin1(searchCase.search));
        QList<int> actualIds;
        for (int row = 0; row < filter.rowCount(); ++row)
            actualIds.append(filter.serverIdAtRow(row));
        if (actualIds != searchCase.expectedIds) {
            qCritical() << "Unexpected results for search" << searchCase.search
                        << actualIds << "expected" << searchCase.expectedIds;
            return 1;
        }
    }
    for (const QString &search : {QStringLiteral("1002-1006"), QStringLiteral("1002+4")}) {
        filter.setMode(QStringLiteral("all"));
        filter.setSearchText(search);
        filter.setHideInvisibleSprites(true);
        if (!require(filter.rowCount() == 2 && filter.serverIdAtRow(0) == 1005
                         && filter.serverIdAtRow(1) == 1006,
                     "ID ranges must honor sprite visibility")) return 1;
        filter.setOrderedIds({1006, 1007, 1005, 1000});
        if (!require(filter.rowCount() == 2 && filter.serverIdAtRow(0) == 1006
                         && filter.serverIdAtRow(1) == 1005,
                     "ID ranges must preserve category membership and ordering")) return 1;
    }
    filter.setMode(QStringLiteral("all"));
    filter.setSearchText(QString());
    filter.setHideInvisibleSprites(true);

    const int revision = spr.itemImagesRevision();
    if (!require(spr.loadFile(sprPath, 0, false, true) && filter.rowCount() == 0
                     && spr.itemImagesRevision() > revision && spr.thumbnailCacheBytes() == 0,
                 "Sprite reload must invalidate old visibility data")) return 1;
    spr.preloadItemImageSources(&dat);
    if (!require(spr.preloadedItemImage(105, firstRevision).isNull()
                     && spr.thumbnailCacheBytes() > 0,
                 "Profile changes must reject stale requests and prepare a fresh thumbnail cache")) return 1;
    if (!require(filter.rowCount() == 3, "Sprite reload must restore current visibility")) return 1;

    const QByteArray brushes = R"({"doodads": {
        "visible": {"lookid": 1000, "alternates": [{"singles": [[1005, 1]]}]},
        "empty": {"lookid": 1005, "alternates": [{"singles": [[1004, 1]]}]},
        "prefab": {"lookid": 1001, "prefab": true, "alternates": [{
            "composites": [{"chance": 1, "tiles": [{"items": [1004, 1006]}]}]
        }]}
    }})";
    BrushStore store;
    if (!require(writeFile(directory.filePath(QStringLiteral("brushes.json")), brushes)
                     && store.loadForDir(directory.path()), "Could not load brush fixtures")) return 1;
    filter.setBrushStore(&store);
    if (!require(filter.rowForServerId(1000) >= 0 && filter.rowForServerId(1005) < 0,
                 "Doodads must be filtered by their preview, not their placeholder sprite")) return 1;
    if (!require(filter.doodadHasVisibleSprite(QStringLiteral("prefab"))
                     && !filter.doodadHasVisibleSprite(QStringLiteral("empty")),
                 "Prefab visibility must check all preview contents")) return 1;
    filter.setUseDoodadPreviews(false);
    if (!require(filter.rowCount() == 3 && filter.rowForServerId(1000) < 0
                     && filter.rowForServerId(1005) >= 0,
                 "Item pickers must filter the displayed sprite instead of its doodad preview")) return 1;
    filter.setSearchText(QStringLiteral("visible"));
    if (!require(filter.rowCount() == 0,
                 "Brush aliases must still honor individual sprite visibility")) return 1;
    filter.setHideInvisibleSprites(false);
    if (!require(filter.rowCount() == 1 && filter.serverIdAtRow(0) == 1000,
                 "Item pickers must retain brush alias search when visibility is disabled")) return 1;
    filter.setSearchText(QString());
    filter.setHideInvisibleSprites(true);
    filter.setUseDoodadPreviews(true);
    if (!require(filter.rowForServerId(1000) >= 0 && filter.rowForServerId(1005) < 0,
                 "Restoring doodad previews must refresh visibility")) return 1;
    store.loadForDir(directory.filePath(QStringLiteral("missing")));
    if (!require(filter.rowForServerId(1000) < 0 && filter.rowForServerId(1005) >= 0,
                 "Brush changes must refresh visibility")) return 1;
    const QString xmlPath = directory.filePath(QStringLiteral("items.xml"));
    const QByteArray names = R"(<items><item id="1006" name="wall"/></items>)";
    if (!require(writeFile(xmlPath, names) && itemsXml.loadFile(xmlPath),
                 "Could not load item names")) return 1;
    filter.setHideInvisibleSprites(false);
    filter.setHideNamedItems(true);
    if (!require(filter.rowCount() == 6 && filter.rowForServerId(1001) < 0
                     && filter.rowForServerId(1005) < 0 && filter.rowForServerId(1006) < 0
                     && filter.rowForServerId(1008) >= 0,
                 "Name filtering must hide OTB/XML names and keep blank or whitespace names")) return 1;
    filter.setOrderedIds({1007, 1001, 1000, 1006});
    if (!require(filter.rowCount() == 2 && filter.serverIdAtRow(0) == 1007
                     && filter.serverIdAtRow(1) == 1000,
                 "Name filtering must preserve category membership and recent/favorite order")) return 1;
    filter.setHideInvisibleSprites(true);
    if (!require(filter.rowCount() == 1 && filter.serverIdAtRow(0) == 1007,
                 "Name and sprite visibility filters must combine")) return 1;
    filter.setSearchText(QStringLiteral("1006"));
    if (!require(filter.rowCount() == 0, "Server ID search must honor name filtering")) return 1;
    filter.setHideNamedItems(false);
    if (!require(filter.rowCount() == 1 && filter.serverIdAtRow(0) == 1006,
                 "Disabling name filtering must restore named search results")) return 1;
    filter.setHideNamedItems(true);
    filter.setSearchText(QStringLiteral("1007"));
    if (!require(filter.rowCount() == 1, "Unnamed items must remain searchable by ID")) return 1;
    filter.setSearchText(QString());
    filter.setMode(QStringLiteral("all"));
    const QByteArray changedNames = R"(<items><item id="1007" name="window"/></items>)";
    if (!require(writeFile(xmlPath, changedNames) && itemsXml.loadFile(xmlPath)
                     && filter.rowCount() == 1 && filter.rowForServerId(1006) >= 0
                     && filter.rowForServerId(1007) < 0,
                 "Reloading XML names must refresh the active name filter")) return 1;
    filter.setHideNamedItems(false);
    filter.setHideInvisibleSprites(false);
    if (!require(filter.rowCount() == 9, "Disabling both filters must restore every item")) return 1;
    // Keep every prepared thumbnail, including collections larger than the old 32 MB budget.
    if (!require(writeFile(datPath, datFile(8300)) && dat.loadFile(datPath),
                 "Could not load large thumbnail fixture")) return 1;
    spr.preloadItemImageSources(&dat);
    const int cacheRevision = spr.itemImagesRevision();
    const qsizetype largePreparedBytes = spr.thumbnailCacheBytes();
    if (!require(largePreparedBytes > 32 * 1024 * 1024, "Large fixture must exceed the former cache budget")) return 1;
    const QImage oldest = spr.preloadedItemImage(105, cacheRevision);
    const QImage recentlyUsed = spr.preloadedItemImage(8408, cacheRevision);
    for (int cid = 109; cid <= 8408; ++cid) {
        if (cid % 100 == 0) spr.preloadedItemImage(8408, cacheRevision);
        if (!require(!spr.preloadedItemImage(cid, cacheRevision).isNull()
                         && spr.thumbnailCacheBytes() == largePreparedBytes,
                     "Scrolling must use prepared thumbnails without changing cache memory")) return 1;
    }
    if (!require(spr.preloadedItemImage(8408, cacheRevision).cacheKey() == recentlyUsed.cacheKey()
                     && spr.preloadedItemImage(105, cacheRevision).cacheKey() == oldest.cacheKey(),
                 "Prepared thumbnails were discarded or recomposed")) return 1;
    std::atomic_bool requesting{false};
    std::thread changingProfile([&] {
        requesting.store(true);
        for (int cid = 109; cid <= 8408; ++cid)
            spr.preloadedItemImage(cid, cacheRevision);
    });
    while (!requesting.load()) std::this_thread::yield();
    spr.loadFile(sprPath, 0, false, true);
    spr.preloadItemImageSources(&dat);
    changingProfile.join();
    if (!require(spr.thumbnailCacheBytes() == largePreparedBytes
                     && spr.preloadedItemImage(105, cacheRevision).isNull(),
                 "In-flight requests polluted the replacement profile cache")) return 1;
    qInfo() << "Palette visibility, retained thumbnails and profile switching checks passed";
    return 0;
}
