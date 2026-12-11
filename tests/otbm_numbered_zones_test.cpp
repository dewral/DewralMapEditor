#include "otbmreader.h"
#include "nodefilereader.h"
#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QRandomGenerator>
#include <QRegion>
#include <QTemporaryDir>
#define CHECK(expr)                                                                                          \
    do {                                                                                                     \
        if (!(expr)) {                                                                                       \
            qCritical() << __LINE__ << #expr;                                                                \
            return false;                                                                                    \
        }                                                                                                    \
    } while (false)

namespace {
void u16(QByteArray &out, quint16 value)
{
    out.append(char(value));
    out.append(char(value >> 8));
}

void u32(QByteArray &out, quint32 value)
{
    u16(out, value);
    u16(out, value >> 16);
}

QByteArray node(int type, QByteArray data, const QByteArray &children = {})
{
    data.prepend(char(type));
    QByteArray out(1, char(0xfe));
    for (char byte : data) {
        if (quint8(byte) >= 0xfd) out.append(char(0xfd));
        out.append(byte);
    }
    return out + children + char(0xff);
}

bool put(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

// Independent fixture follows fridaii/RME-ZONES: TILE_FLAGS 0x40,
// little-endian U16 list followed by U16 zero, then ordinary tile attributes.
QByteArray fixture(bool terminate = true, bool odd = false)
{
    QByteArray header, area, tile;
    u32(header, 2);
    u16(header, 512);
    u16(header, 512);
    u32(header, 2);
    u32(header, 22);
    u16(area, 100);
    u16(area, 100);
    area.append(char(7));
    tile.append(QByteArray(2, '\0'));
    tile.append(char(3));
    u32(tile, 0x45);
    u16(tile, 7);
    u16(tile, 65535);
    u16(tile, 7); // duplicate and escaped marker bytes
    if (terminate) {
        u16(tile, 0);
        tile.append(char(9));
        u16(tile, 100);
    }
    if (odd) tile.append(char(9));
    return QByteArray(4, '\0') + node(0, header, node(2, {}, node(4, area, node(5, tile))));
}

bool has(const OtbmReader &map, int id, int x = 100)
{
    const auto *tile = map.tileAt(x, 100, 7);
    return tile && tile->zone_ids.contains(uint16_t(id));
}

bool checkWire(const QString &path, bool extended)
{
    NodeFileReader file;
    CHECK(file.loadFile(path, {QByteArray(4, '\0')}));
    auto tile = file.rootNode().children()[0].children()[0].children()[0];
    uint8_t byte;
    uint16_t id;
    uint32_t flags;
    CHECK(tile.getU8(byte) && byte == 5 && tile.skip(2));
    CHECK(tile.getU8(byte) && byte == 3 && tile.getU32(flags));
    CHECK(flags == (extended ? 0x45u : 5u));
    if (extended)
        CHECK(tile.getU16(id) && id == 7 && tile.getU16(id) && id == 65535 && tile.getU16(id) && id == 0);
    CHECK(tile.bytesRemaining() == 0 && tile.children().size() == 1);
    return true;
}

bool namedZones(const QTemporaryDir &dir)
{
    const auto source = dir.filePath("named.otbm");
    const auto names = dir.filePath("named.zones.xml");
    const auto copy = dir.filePath("named-copy.otbm");
    const auto recovery = dir.filePath("named-recovery.otbm");
    OtbmReader map;
    CHECK(put(source, fixture()) && map.loadFile(source));
    CHECK(map.canNameZones() && map.zoneName(7).isEmpty());
    CHECK(!map.setZoneName(0, "Invalid") && !map.setZoneName(65536, "Invalid"));
    CHECK(map.setZoneName(7, "Arena %2") && map.zoneDisplayName(7) == "Arena %2 (#7)");
    CHECK(map.setZoneName(7, QStringLiteral(" Arena & <Gate> ")) && map.isDirty());
    CHECK(map.setZoneName(1, "Reserved") && map.nextZoneId() == 2);
    CHECK(map.saveFile(source) && checkWire(source, true) && QFile::exists(names));
    CHECK(map.saveFile(copy) && QFile::exists(dir.filePath("named-copy.zones.xml")));
    OtbmReader loaded;
    CHECK(loaded.loadFile(source) && loaded.zoneName(7) == "Arena & <Gate>");
    CHECK(loaded.loadFile(copy) && loaded.zoneName(7) == "Arena & <Gate>" && has(loaded, 7));
    CHECK(OtbmReader::writeRecoverySnapshot(map.createRecoverySnapshot(), recovery).isEmpty());
    OtbmReader recovered;
    CHECK(recovered.loadFile(recovery) && recovered.zoneName(1) == "Reserved");
    CHECK(loaded.adoptLoadedState(recovered) && loaded.zoneName(7) == "Arena & <Gate>");
    const auto imported = loaded.importFile(source, 10, 0, 0, false, false, 2);
    CHECK(imported.value("success").toBool());
    const int remapped = imported.value("zoneIdMapping").toMap().value("7").toInt();
    CHECK(remapped == 2 && loaded.zoneName(remapped) == "Arena & <Gate>" && has(loaded, remapped, 110));
    CHECK(map.setZoneName(7, {}) && map.setZoneName(1, {}) && map.saveFile(source));
    CHECK(QFile::exists(names + ".bak"));
    CHECK(loaded.loadFile(source) && loaded.zoneName(7).isEmpty() && has(loaded, 7));
    CHECK(put(names, "<zones>") && loaded.loadFile(source) && !loaded.canNameZones());
    CHECK(!loaded.setZoneName(7, "Replacement") && loaded.saveFile(source));
    QFile unread(names);
    CHECK(unread.open(QIODevice::ReadOnly) && unread.readAll() == "<zones>");

    const auto canary = dir.filePath("named-canary.otbm");
    CHECK(map.newMap(512, 512, 1511, 4, 4, 1));
    map.setNumberedZonesEnabled(true);
    CHECK(map.editNumberedZone(100, 100, 7, 7) && map.setZoneName(7, "Canary Arena"));
    CHECK(map.saveFile(canary) && QFile::exists(dir.filePath("named-canary-zones.xml")));
    CHECK(loaded.loadFile(canary) && loaded.zoneName(7) == "Canary Arena" && has(loaded, 7));
    CHECK(loaded.setZoneName(7, {}) && loaded.saveFile(canary));
    CHECK(map.loadFile(canary) && map.zoneName(7).isEmpty() && has(map, 7));
    return true;
}

bool tests(const QTemporaryDir &dir)
{
    const auto input = dir.filePath("rme.otbm"), output = dir.filePath("out.otbm");
    OtbmReader map;
    CHECK(map.newMap(512, 512, 860, 2, 22) && !map.numberedZonesEnabled());
    CHECK(map.placeItem(100, 100, 7, 100, 0, false, true));
    CHECK(!map.editNumberedZone(100, 100, 7, 7));
    CHECK(put(input, fixture()) && map.loadFile(input));
    CHECK(map.numberedZonesEnabled() && map.tileFlags(100, 100, 7) == 5);
    CHECK(has(map, 7) && has(map, 65535) && map.tileAt(100, 100, 7)->zone_ids.values().size() == 2);
    CHECK(map.saveFile(output) && checkWire(output, true));
    OtbmReader loaded;
    CHECK(loaded.loadFile(output) && has(loaded, 65535));
    CHECK(!map.editNumberedZone(100, 100, 7, 7) && !map.editNumberedZone(100, 100, 7, 65536));
    CHECK(map.editNumberedZone(100, 100, 7, 7, true) && !has(map, 7) && has(map, 65535));
    CHECK(map.undo() && has(map, 7) && has(map, 65535));
    CHECK(map.redo() && !has(map, 7) && has(map, 65535));
    CHECK(map.editNumberedZone(100, 100, 7, 0) && map.tileAt(100, 100, 7)->zone_ids.empty());
    CHECK(map.undo() && has(map, 65535));
    CHECK(map.editNumberedZone(100, 100, 7, 7));
    auto snapshot = map.createRecoverySnapshot();
    CHECK(map.editNumberedZone(100, 100, 7, 65535, true));
    const auto recovery = dir.filePath("recovery.otbm");
    CHECK(OtbmReader::writeRecoverySnapshot(snapshot, recovery).isEmpty());
    OtbmReader recovered;
    CHECK(recovered.loadFile(recovery) && has(recovered, 7) && has(recovered, 65535));
    CHECK(map.undo() && has(map, 65535));
    map.setNumberedZonesEnabled(false);
    CHECK(map.saveFile(output) && checkWire(output, false));
    CHECK(has(map, 7) && has(map, 65535)); // ordinary output never destroys the in-memory zones
    CHECK(loaded.loadFile(output) && !loaded.numberedZonesEnabled() && loaded.tileFlags(100, 100, 7) == 5);
    CHECK(loaded.tileAt(100, 100, 7)->zone_ids.empty());
    CHECK(map.saveRecoveryFile(recovery) && !map.numberedZonesEnabled());
    CHECK(recovered.loadFile(recovery) && has(recovered, 65535));
    snapshot = map.createRecoverySnapshot();
    CHECK(OtbmReader::writeRecoverySnapshot(snapshot, recovery).isEmpty());
    CHECK(recovered.loadFile(recovery) && has(recovered, 7));
    CHECK(map.adoptLoadedState(recovered) && map.numberedZonesEnabled() && has(map, 65535));
    map.beginUndoGroup();
    for (int x = 101; x < 201; ++x) {
        CHECK(map.placeItem(x, 100, 7, 100, 0, false, true));
        CHECK(map.editNumberedZone(x, 100, 7, 42));
    }
    map.endUndoGroup();
    CHECK(has(map, 42, 200) && map.undo() && !map.tileAt(200, 100, 7));
    CHECK(map.redo() && has(map, 42, 200));
    // An empty tile carrying zones is not discarded by cleanup.
    CHECK(map.removeTopItem(200, 100, 7));
    map.cleanupMap({}, false, true, false, false, false);
    CHECK(has(map, 42, 200));
    CHECK(put(input, fixture(false)) && !loaded.loadFile(input));
    CHECK(put(input, fixture(false, true)) && !loaded.loadFile(input));
    CHECK(map.newMap(512, 512, 860, 2, 22) && !map.numberedZonesEnabled());
    return true;
}
}

// Builds the expected index one cell at a time, the slow but obvious way.
bool zoneIndexMatchesTiles(const OtbmReader &map)
{
    QMap<int, QMap<int, QRegion>> expected;
    for (const OtbmTile &tile : map.tiles())
        for (auto id : tile.zone_ids.values()) expected[id][tile.z] |= QRect(tile.x, tile.y, 1, 1);
    QVariantList expectedIds;
    for (auto id = expected.cbegin(); id != expected.cend(); ++id) expectedIds.append(id.key());
    CHECK(map.zoneIds() == expectedIds);
    for (int id = 1; id <= 6; ++id)
        for (int floor = 0; floor <= 15; ++floor)
            CHECK(map.zoneGeometry(id, floor).xored(expected.value(id).value(floor)).isEmpty());
    return true;
}

bool zoneIndexAcrossUndo()
{
    QRandomGenerator random(7);
    const auto paint = [&random](OtbmReader &map, int firstId) {
        map.beginUndoGroup();
        for (int y = 0; y < 120; ++y)
            for (int x = 0; x < 120; ++x) {
                if (random.bounded(100) < 55) continue;
                TileZoneIds ids;
                ids.add(uint16_t(firstId + random.bounded(3)));
                if (random.bounded(10) == 0) ids.add(uint16_t(firstId + 3));
                map.setTileZoneIds(x, y, random.bounded(10) == 0 ? 6 : 7, ids);
            }
        map.endUndoGroup();
    };

    OtbmReader incremental;
    CHECK(incremental.newMap(512, 512, 1098, 3, 57));
    for (int y = 0; y < 60; ++y)
        for (int x = 0; x < 60; ++x) CHECK(incremental.addItem(x, y, 7, 100));
    CHECK(zoneIndexMatchesTiles(incremental));
    paint(incremental, 1);
    CHECK(zoneIndexMatchesTiles(incremental));
    paint(incremental, 2);
    CHECK(zoneIndexMatchesTiles(incremental));
    CHECK(incremental.undo() && zoneIndexMatchesTiles(incremental));
    CHECK(incremental.undo() && zoneIndexMatchesTiles(incremental));
    CHECK(incremental.zoneIds().isEmpty());
    CHECK(incremental.redo() && zoneIndexMatchesTiles(incremental));
    CHECK(incremental.redo() && zoneIndexMatchesTiles(incremental));

    // Edits made before the first query leave the index dirty; the rebuild must agree.
    OtbmReader rebuilt;
    CHECK(rebuilt.newMap(512, 512, 1098, 3, 57));
    paint(rebuilt, 1);
    paint(rebuilt, 2);
    CHECK(rebuilt.undo() && zoneIndexMatchesTiles(rebuilt));
    return true;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    return dir.isValid() && tests(dir) && namedZones(dir) && zoneIndexAcrossUndo() ? 0 : 1;
}
