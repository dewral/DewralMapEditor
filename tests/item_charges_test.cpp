#include "itemsxmlreader.h"
#include "otbmreader.h"
#include "otbreader.h"

#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QTemporaryDir>

#define CHECK(expr)                                                                                          \
    do {                                                                                                     \
        if (!(expr)) {                                                                                       \
            qCritical() << "Failed at" << __LINE__ << #expr;                                                 \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (false)

namespace {

constexpr int kGround = 100;
constexpr int kXmlCharged = 2197;
constexpr int kFlagCharged = 2198;
constexpr int kRune = 2261;
constexpr int kSword = 2376;

void u16(QByteArray &out, quint16 value)
{
    out.append(static_cast<char>(value & 255));
    out.append(static_cast<char>(value >> 8));
}

void u32(QByteArray &out, quint32 value)
{
    u16(out, value & 65535);
    u16(out, value >> 16);
}

QByteArray node(int type, const QByteArray &properties, const QByteArray &children = {})
{
    QByteArray out(1, static_cast<char>(0xfe));
    out.append(static_cast<char>(type));
    for (char byte : properties) {
        if (static_cast<quint8>(byte) >= 0xfd) out.append(static_cast<char>(0xfd));
        out.append(byte);
    }
    return out + children + QByteArray(1, static_cast<char>(0xff));
}

bool writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QByteArray otbItem(int id, int group, quint32 flags)
{
    QByteArray data;
    u32(data, flags);
    for (int attribute : {0x10, 0x11}) {
        data.append(static_cast<char>(attribute));
        u16(data, 2);
        u16(data, id);
    }
    return node(group, data);
}

QByteArray otbBytes()
{
    QByteArray root(4, '\0');
    root.append(char(1));
    u16(root, 12);
    u32(root, 3);
    u32(root, 20);
    u32(root, 0);
    return QByteArrayLiteral("OTBI")
        + node(0, root,
            otbItem(kGround, 1, 0) + otbItem(kXmlCharged, 0, 0) + otbItem(kFlagCharged, 0, 1u << 22)
                + otbItem(kRune, 6, 0) + otbItem(kSword, 0, 0));
}

}

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    QTemporaryDir directory;
    CHECK(directory.isValid());

    const QString otbPath = directory.filePath("items.otb");
    const QString xmlPath = directory.filePath("items.xml");
    CHECK(writeFile(otbPath, otbBytes()));
    CHECK(writeFile(xmlPath,
        "<items><item id=\"2197\" name=\"stone skin amulet\"><attribute key=\"charges\" value=\"5\"/></item>"
        "<item id=\"2376\" name=\"sword\"/></items>"));
    ItemsXmlReader xml;
    CHECK(xml.loadFile(xmlPath));
    OtbReader definitions;
    CHECK(definitions.loadFile(otbPath));
    CHECK(!definitions.isChargeableForServerId(kXmlCharged));
    definitions.setItemsXml(&xml);
    CHECK(definitions.isChargeableForServerId(kXmlCharged));
    CHECK(definitions.isChargeableForServerId(kFlagCharged));
    CHECK(definitions.isChargeableForServerId(kRune));
    CHECK(!definitions.isChargeableForServerId(kSword));
    CHECK(!definitions.isChargeableForServerId(65000));
    CHECK(definitions.defaultChargesForServerId(kXmlCharged) == 5);
    CHECK(definitions.defaultChargesForServerId(kFlagCharged) == 1);

    OtbmReader map;
    CHECK(map.newMap(512, 512, 860, 3, 20));
    for (int id : {kGround, kXmlCharged, kFlagCharged, kSword})
        CHECK(map.addItem(100, 100, 7, static_cast<uint16_t>(id)));

    const auto charges = static_cast<uint8_t>(OtbmAttribute::Charges);
    const auto runeCharges = static_cast<uint8_t>(OtbmAttribute::RuneCharges);
    CHECK(map.setItemChargesAt(100, 100, 7, 1, 1));
    CHECK(!map.setItemChargesAt(100, 100, 7, 1, 1));
    CHECK(map.setItemChargesAt(100, 100, 7, 2, 3000));
    CHECK(map.undo());
    CHECK(!map.tileAt(100, 100, 7)->items[2].has_subtype_attribute);
    CHECK(map.setItemChargesAt(100, 100, 7, 2, 3000));

    const QString output = directory.filePath("charges.otbm");
    CHECK(map.saveFile(output));
    OtbmReader reloaded;
    CHECK(reloaded.loadFile(output));
    const OtbmTile *tile = reloaded.tileAt(100, 100, 7);
    CHECK(tile && tile->items.size() == 4);
    CHECK(tile->items[1].count == 1 && tile->items[1].subtype_attribute == charges);
    CHECK(tile->items[1].has_subtype_attribute);
    CHECK(tile->items[2].count == 3000 && tile->items[2].subtype_attribute == charges);
    CHECK(!tile->items[3].has_subtype_attribute);

    OtbmMapItem rune;
    rune.server_id = kRune;
    rune.count = 2;
    rune.subtype_attribute = runeCharges;
    rune.has_subtype_attribute = true;
    CHECK(map.placeItem(101, 100, 7, rune, 0, false, false));
    CHECK(map.setItemChargesAt(101, 100, 7, 0, 200));
    CHECK(map.tileAt(101, 100, 7)->items[0].subtype_attribute == runeCharges);
    CHECK(map.setItemChargesAt(101, 100, 7, 0, 300));
    CHECK(map.tileAt(101, 100, 7)->items[0].subtype_attribute == charges);

    qInfo() << "Item charges detection, editing, undo and save passed";
    return 0;
}
