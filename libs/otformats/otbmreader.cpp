#include "otbmreader.h"
#include "loadprofile.h"
#include "otbmtextcodec.h"

#include <QCoreApplication>
#include <QEventLoop>
#include "nodefilereader.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QFileInfo>
#include <QHash>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <utility>

OtbmItemExtra::OtbmItemExtra() = default;
OtbmItemExtra::~OtbmItemExtra() = default;
OtbmItemExtra::OtbmItemExtra(OtbmItemExtra &&other) noexcept = default;
OtbmItemExtra &OtbmItemExtra::operator=(OtbmItemExtra &&other) noexcept = default;

OtbmItemExtra::OtbmItemExtra(const OtbmItemExtra &other)
    : text(other.text), description(other.description),
      text_original(other.text_original), description_original(other.description_original),
      has_teleport(other.has_teleport), tele_x(other.tele_x), tele_y(other.tele_y),
      tele_z(other.tele_z), door_id(other.door_id), tier(other.tier),
      podium_raw(other.podium_raw), has_attribute_map(other.has_attribute_map),
      attribute_map(other.attribute_map), depot_id(other.depot_id),
      action_id(other.action_id), unique_id(other.unique_id),
      children(other.children
                   ? std::make_unique<std::vector<OtbmMapItem>>(*other.children)
                   : nullptr)
{
}

OtbmItemExtra &OtbmItemExtra::operator=(const OtbmItemExtra &other)
{
    if (this == &other) return *this;
    text = other.text;
    description = other.description;
    text_original = other.text_original;
    description_original = other.description_original;
    has_teleport = other.has_teleport;
    tele_x = other.tele_x;
    tele_y = other.tele_y;
    tele_z = other.tele_z;
    door_id = other.door_id;
    tier = other.tier;
    podium_raw = other.podium_raw;
    has_attribute_map = other.has_attribute_map;
    attribute_map = other.attribute_map;
    depot_id = other.depot_id;
    action_id = other.action_id;
    unique_id = other.unique_id;
    children = other.children
                   ? std::make_unique<std::vector<OtbmMapItem>>(*other.children)
                   : nullptr;
    return *this;
}

namespace {

struct NodeWriter {
    explicit NodeWriter(QIODevice *device) : m_device(device) { }

    ~NodeWriter() { flush(); }

    bool finish() { return flush(); }
    bool ok() const { return m_ok; }
    QString errorString() const {
        if (!m_error.isEmpty()) return m_error;
        return m_device ? m_device->errorString() : QStringLiteral("No output device");
    }

    void raw(uint8_t b) {
        if (!m_ok) return;
        m_buffer[m_used++] = static_cast<char>(b);
        if (m_used == m_buffer.size()) flush();
    }
    void data(uint8_t b) {
        if (b == 0xFD || b == 0xFE || b == 0xFF) raw(0xFD);
        raw(b);
    }
    void u16(uint16_t v) { data(v & 0xFF); data((v >> 8) & 0xFF); }
    void u32(uint32_t v) { data(v & 0xFF); data((v >> 8) & 0xFF); data((v >> 16) & 0xFF); data((v >> 24) & 0xFF); }
    void bytes(const QByteArray &value) {
        for (char byte : value) data(static_cast<uint8_t>(byte));
    }
    void str(const QString &s, const QByteArray &original = {}) {
        const QByteArray b = encodeMapText(s, original);
        if (b.size() > std::numeric_limits<uint16_t>::max()) {
            m_error = QStringLiteral("OTBM text exceeds the 65535-byte limit");
            m_ok = false;
            return;
        }
        u16(static_cast<uint16_t>(b.size()));
        for (char c : b) data(static_cast<uint8_t>(c));
    }
    void start(uint8_t type) { raw(0xFE); data(type); }
    void end() { raw(0xFF); }

private:
    bool flush() {
        if (!m_ok || m_used == 0) return m_ok;
        const qint64 size = static_cast<qint64>(m_used);
        if (!m_device || m_device->write(m_buffer.data(), size) != size) {
            m_ok = false;
            return false;
        }
        m_used = 0;
        return true;
    }

    QIODevice *m_device = nullptr;
    std::vector<char> m_buffer = std::vector<char>(64 * 1024);
    size_t m_used = 0;
    QString m_error;
    bool m_ok = true;
};

void appendU32(QByteArray &out, uint32_t value)
{
    out.append(static_cast<char>(value & 0xFF));
    out.append(static_cast<char>((value >> 8) & 0xFF));
    out.append(static_cast<char>((value >> 16) & 0xFF));
    out.append(static_cast<char>((value >> 24) & 0xFF));
}

uint32_t rawU32(const QByteArray &raw)
{
    const auto *p = reinterpret_cast<const uchar *>(raw.constData());
    return static_cast<uint32_t>(p[0])
         | (static_cast<uint32_t>(p[1]) << 8)
         | (static_cast<uint32_t>(p[2]) << 16)
         | (static_cast<uint32_t>(p[3]) << 24);
}

QByteArray integerAttributeValue(int32_t value)
{
    QByteArray raw;
    appendU32(raw, static_cast<uint32_t>(value));
    return raw;
}

QByteArray stringAttributeValue(const QString &value, const QByteArray &original = {})
{
    const QByteArray bytes = encodeMapText(value, original);
    QByteArray raw;
    appendU32(raw, static_cast<uint32_t>(bytes.size()));
    raw.append(bytes);
    return raw;
}

bool isManagedAttribute(const OtbmItemExtra::NamedAttribute &attribute)
{
    if (attribute.type == 2) {
        return attribute.key == QByteArrayLiteral("aid")
            || attribute.key == QByteArrayLiteral("uid")
            || attribute.key == QByteArrayLiteral("tier");
    }
    if (attribute.type == 1) {
        return attribute.key == QByteArrayLiteral("text")
            || attribute.key == QByteArrayLiteral("desc");
    }
    return false;
}

void writeAttributeMap(NodeWriter &w, const OtbmMapItem &item)
{
    const OtbmItemExtra &extra = *item.extra;
    std::vector<OtbmItemExtra::NamedAttribute> attributes;
    attributes.reserve(extra.attribute_map.size() + 5);

    for (const auto &attribute : extra.attribute_map) {
        if (!isManagedAttribute(attribute)) attributes.push_back(attribute);
    }
    auto addInteger = [&attributes](const char *key, uint32_t value) {
        if (value == 0) return;
        attributes.push_back({QByteArray(key), 2,
                              integerAttributeValue(static_cast<int32_t>(value))});
    };
    auto addString = [&attributes](const char *key, const QString &value, const QByteArray &original) {
        if (value.isEmpty()) return;
        attributes.push_back({QByteArray(key), 1, stringAttributeValue(value, original)});
    };

    addInteger("aid", item.actionId());
    addInteger("uid", item.uniqueId());
    addString("text", extra.text, extra.text_original);
    addString("desc", extra.description, extra.description_original);
    addInteger("tier", extra.tier);

    w.data(static_cast<uint8_t>(OtbmAttribute::AttributeMap));
    w.u16(static_cast<uint16_t>(attributes.size()));
    for (const auto &attribute : attributes) {
        w.u16(static_cast<uint16_t>(attribute.key.size()));
        w.bytes(attribute.key);
        w.data(attribute.type);
        w.bytes(attribute.value_raw);
    }
}

bool validateLegacyItem(const OtbmMapItem &item, const OtbmItemTypes &types, QString &error)
{
    if (!types.known.test(item.server_id)) {
        error = QStringLiteral("Saving item %1 in OTBM 1 requires matching items.otb definitions")
                    .arg(item.server_id);
        return false;
    }
    if (types.subtype.test(item.server_id) && item.count > 255) {
        error = QStringLiteral("Item %1 has a subtype outside the OTBM 1 range (0-255)")
                    .arg(item.server_id);
        return false;
    }
    for (const OtbmMapItem &child : item.childItems())
        if (!validateLegacyItem(child, types, error)) return false;
    return true;
}

void writeMapItem(NodeWriter &w, const OtbmMapItem &item,
                  const OtbmItemTypes *legacyTypes = nullptr)
{
    w.start(static_cast<uint8_t>(OtbmNode::Item));
    w.u16(item.server_id);
    const bool inlineSubtype = legacyTypes && legacyTypes->subtype.test(item.server_id);
    if (inlineSubtype) w.data(static_cast<uint8_t>(item.count));
    const bool useAttributeMap = item.extra && item.extra->has_attribute_map;
    if (!inlineSubtype && (item.has_subtype_attribute || item.count > 1)) {
        const auto subtypeAttribute =
            static_cast<OtbmAttribute>(item.subtype_attribute);
        if (subtypeAttribute == OtbmAttribute::Charges) {
            w.data(static_cast<uint8_t>(OtbmAttribute::Charges));
            w.u16(item.count);
        } else {
            w.data(subtypeAttribute == OtbmAttribute::RuneCharges
                       ? static_cast<uint8_t>(OtbmAttribute::RuneCharges)
                       : static_cast<uint8_t>(OtbmAttribute::Count));
            w.data(static_cast<uint8_t>(std::min<uint16_t>(item.count, 255)));
        }
    }
    if (!useAttributeMap && item.actionId()) { w.data(static_cast<uint8_t>(OtbmAttribute::ActionId)); w.u16(static_cast<uint16_t>(item.actionId())); }
    if (!useAttributeMap && item.uniqueId()) { w.data(static_cast<uint8_t>(OtbmAttribute::UniqueId)); w.u16(static_cast<uint16_t>(item.uniqueId())); }
    if (item.depotId())  { w.data(static_cast<uint8_t>(OtbmAttribute::DepotId));  w.u16(item.depotId()); }

    if (item.extra) {
        const OtbmItemExtra &e = *item.extra;
        if (useAttributeMap) {
            writeAttributeMap(w, item);
        }
        if (!useAttributeMap && !e.text.isEmpty()) {
            w.data(static_cast<uint8_t>(OtbmAttribute::Text));
            w.str(e.text, e.text_original);
        }
        if (!useAttributeMap && !e.description.isEmpty()) {
            w.data(static_cast<uint8_t>(OtbmAttribute::Desc));
            w.str(e.description, e.description_original);
        }
        if (e.has_teleport) {
            w.data(static_cast<uint8_t>(OtbmAttribute::TeleportDest));
            w.u16(e.tele_x);
            w.u16(e.tele_y);
            w.data(e.tele_z);
        }
        if (e.door_id) {
            w.data(static_cast<uint8_t>(OtbmAttribute::HouseDoorId));
            w.data(e.door_id);
        }
        if (!useAttributeMap && e.tier) {
            w.data(static_cast<uint8_t>(OtbmAttribute::Tier));
            w.data(e.tier);
        }
        if (e.podium_raw.size() == 15) {
            w.data(static_cast<uint8_t>(OtbmAttribute::PodiumOutfit));
            for (char b : e.podium_raw) {
                w.data(static_cast<uint8_t>(b));
            }
        }
    }
    for (const OtbmMapItem &child : item.childItems()) {
        writeMapItem(w, child, legacyTypes);
    }
    w.end();
}

}

namespace {

bool readAttributeMap(BinaryNode &node, OtbmMapItem &item)
{
    uint16_t count = 0;
    if (!node.getU16(count)) return false;

    OtbmItemExtra &extra = item.ensureExtra();
    extra.has_attribute_map = true;
    extra.attribute_map.reserve(extra.attribute_map.size() + count);

    for (uint16_t i = 0; i < count; ++i) {
        uint16_t keyLength = 0;
        QByteArray key;
        uint8_t type = 0;
        if (!node.getU16(keyLength) || !node.readBytes(keyLength, key) || !node.getU8(type))
            return false;

        QByteArray valueRaw;
        qsizetype valueSize = 0;
        switch (type) {
        case 0:
            break;
        case 1: {
            uint32_t length = 0;
            if (!node.getU32(length)) return false;
            appendU32(valueRaw, length);
            if (length > static_cast<uint32_t>(node.bytesRemaining())) return false;
            QByteArray stringBytes;
            if (!node.readBytes(static_cast<qsizetype>(length), stringBytes)) return false;
            valueRaw.append(stringBytes);
            break;
        }
        case 2:
        case 3:
            valueSize = 4;
            break;
        case 4:
            valueSize = 1;
            break;
        case 5:
            valueSize = 8;
            break;
        default:

            return false;
        }
        if (valueSize > 0) {
            if (!node.readBytes(valueSize, valueRaw)) return false;
        }

        extra.attribute_map.push_back({key, type, valueRaw});

        if (type == 2 && valueRaw.size() == 4) {
            const uint32_t value = rawU32(valueRaw);
            if (key == QByteArrayLiteral("aid")) item.setActionId(value);
            else if (key == QByteArrayLiteral("uid")) item.setUniqueId(value);
            else if (key == QByteArrayLiteral("tier")) extra.tier = value;
        } else if (type == 1 && valueRaw.size() >= 4) {
            const uint32_t length = rawU32(valueRaw);
            if (length == static_cast<uint32_t>(valueRaw.size() - 4)) {
                const QByteArray bytes = valueRaw.mid(4);
                const QString value = decodeMapText(bytes);
                if (key == QByteArrayLiteral("text")) {
                    extra.text = value;
                    extra.text_original = bytes;
                } else if (key == QByteArrayLiteral("desc")) {
                    extra.description = value;
                    extra.description_original = bytes;
                }
            }
        }
    }
    return true;
}

bool readItemAttribute(BinaryNode &node, OtbmAttribute attr, OtbmMapItem &item)
{
    switch (attr) {
    case OtbmAttribute::Count:
    case OtbmAttribute::RuneCharges: {
        uint8_t value = 0;
        if (!node.getU8(value)) return false;
        item.count = value;
        item.subtype_attribute = static_cast<uint8_t>(attr);
        item.has_subtype_attribute = true;
        return true;
    }
    case OtbmAttribute::Charges: {
        uint16_t value = 0;
        if (!node.getU16(value)) return false;
        item.count = value;
        item.subtype_attribute = static_cast<uint8_t>(attr);
        item.has_subtype_attribute = true;
        return true;
    }
    case OtbmAttribute::ActionId: {
        uint16_t value = 0;
        if (!node.getU16(value)) return false;
        item.setActionId(value);
        return true;
    }
    case OtbmAttribute::UniqueId: {
        uint16_t value = 0;
        if (!node.getU16(value)) return false;
        item.setUniqueId(value);
        return true;
    }
    case OtbmAttribute::DepotId: {
        uint16_t value = 0;
        if (!node.getU16(value)) return false;
        item.setDepotId(value);
        return true;
    }

    case OtbmAttribute::Text: {
        OtbmItemExtra &extra = item.ensureExtra();
        return node.getString(extra.text, &extra.text_original);
    }
    case OtbmAttribute::Desc: {
        OtbmItemExtra &extra = item.ensureExtra();
        return node.getString(extra.description, &extra.description_original);
    }
    case OtbmAttribute::TeleportDest: {
        uint16_t x = 0, y = 0;
        uint8_t z = 0;
        if (!node.getU16(x) || !node.getU16(y) || !node.getU8(z)) return false;
        OtbmItemExtra &e = item.ensureExtra();
        e.has_teleport = true;
        e.tele_x = x;
        e.tele_y = y;
        e.tele_z = z;
        return true;
    }
    case OtbmAttribute::HouseDoorId: {
        uint8_t value = 0;
        if (!node.getU8(value)) return false;
        item.ensureExtra().door_id = value;
        return true;
    }
    case OtbmAttribute::Tier: {
        uint8_t value = 0;
        if (!node.getU8(value)) return false;
        item.ensureExtra().tier = value;
        return true;
    }
    case OtbmAttribute::PodiumOutfit: {

        QByteArray raw;
        if (!node.readBytes(15, raw)) return false;
        item.ensureExtra().podium_raw = raw;
        return true;
    }
    case OtbmAttribute::AttributeMap:
        return readAttributeMap(node, item);
    default:

        return false;
    }
}

QVariantMap itemToVariant(const OtbmMapItem &item)
{
    QVariantMap map;
    map.insert(QStringLiteral("serverId"), item.server_id);
    map.insert(QStringLiteral("count"), item.count);
    map.insert(QStringLiteral("isGround"), item.is_ground);
    if (item.actionId()) map.insert(QStringLiteral("actionId"), item.actionId());
    if (item.uniqueId()) map.insert(QStringLiteral("uniqueId"), item.uniqueId());
    if (item.depotId()) map.insert(QStringLiteral("depotId"), item.depotId());

    if (item.extra) {
        const OtbmItemExtra &e = *item.extra;
        if (!e.text.isEmpty()) map.insert(QStringLiteral("text"), e.text);
        if (!e.description.isEmpty()) map.insert(QStringLiteral("description"), e.description);
        if (e.has_teleport) {
            map.insert(QStringLiteral("teleportX"), e.tele_x);
            map.insert(QStringLiteral("teleportY"), e.tele_y);
            map.insert(QStringLiteral("teleportZ"), e.tele_z);
        }
        if (e.door_id) map.insert(QStringLiteral("doorId"), e.door_id);
        if (e.tier) map.insert(QStringLiteral("tier"), e.tier);
    }
    return map;
}

}

OtbmReader::OtbmReader(QObject *parent)
    : QObject(parent)
{

    connect(this, &OtbmReader::mapChanged, this, [this] { setDirty(true); });
    const auto refreshZones=[this]{if(m_undoGrouping)return;for(const auto &id:zoneIds())zoneAreas(id.toInt());};
    connect(this,&OtbmReader::mapChanged,this,refreshZones);
    connect(this,&OtbmReader::loadedChanged,this,refreshZones);
    connect(this,&OtbmReader::zonesChanged,this,refreshZones);
}

void OtbmReader::setDirty(bool d)
{
    if (m_dirty == d) return;
    m_dirty = d;
    emit dirtyChanged();
}

OtbmReader::~OtbmReader() = default;

void OtbmReader::reset()
{
    invalidateZoneIndex();m_reservedZoneIds.clear();
    m_tiles.clear();
    m_posIndex.clear();
    m_undoStack.clear();
    m_redoStack.clear();
    m_undoBytes = 0;
    m_redoBytes = 0;
    m_currentGroup = UndoAction{};
    m_groupRecorded.clear();
    m_undoGrouping = false;
    m_editOperationCount = 0;
    m_changedTileCount = 0;
    m_towns.clear();
    m_waypoints.clear();
    m_houses.clear();
    m_otbmVersion = 0;
    m_numberedZonesEnabled = false;
    m_width = 0;
    m_height = 0;
    m_otbItemsMajor = 0;
    m_otbItemsMinor = 0;
    m_description.clear();
    m_descriptionOriginal.clear();
    m_spawnFileOriginal.clear();
    m_houseFileOriginal.clear();
    m_spawnFile.clear();
    m_houseFile.clear();
    m_canary = OtbmCanarySidecars{};
    m_zoneNames.clear();
    m_zoneNamesLoaded = false;
    m_spawnsXmlLoaded = false;
    m_housesXmlLoaded = false;
    m_spawnsModified = false;
    m_housesModified = false;
    m_itemCount = 0;
    m_loaded = false;
    m_errorString.clear();
    m_filePath.clear();
    setDirty(false);

    emit loadedChanged();
    emit errorChanged();
    emit filePathChanged();
}

void OtbmReader::setError(const QString &message)
{
    m_errorString = message;
    emit errorChanged();
}

bool OtbmReader::abortLoad(QString message)
{

    reset();
    setError(message.isEmpty() ? QStringLiteral("Failed to load the OTBM file")
                               : message);
    finishLoading(false);
    return false;
}

void OtbmReader::reportLoadingProgress(int progress, const QString &stage)
{
    progress = std::clamp(progress, 0, 100);
    if (m_loading && !m_detachedLoading && progress < m_loadingProgress) return;
    if (m_loadingProgress != progress) {
        m_loadingProgress = progress;
        emit loadingProgressChanged();
    }
    if (m_loadingStage != stage) {
        LoadProfile::record(stage);
        m_loadingStage = stage;
        emit loadingStageChanged();
    }
    if (m_detachedProgress) m_detachedProgress(progress, stage);
    // Some synchronous client-data loaders still use this method to keep the
    // loading dialog repainting. Posted progress updates can arrive while
    // processEvents() is active, so never enter a second nested event loop.
    // Without this guard a large map can build a recursive chain of queued
    // progress callbacks and eventually overflow the GUI thread stack.
    static thread_local bool processingEvents = false;
    // Queued background progress is already delivered by the GUI event loop.
    // Pumping events here can reenter QML/model updates while adopting a map.
    if (!m_detachedLoading && !m_backgroundLoading && !processingEvents) {
        processingEvents = true;
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 5);
        processingEvents = false;
    }
}

void OtbmReader::finishLoading(bool success)
{
    reportLoadingProgress(success ? 100 : m_loadingProgress,
                          success ? QStringLiteral("Map ready")
                                  : QStringLiteral("Unable to load map"));
    if (m_loading) {
        m_loading = false;
        emit loadingChanged();
    }
    m_backgroundLoading = false;
}

QVariantMap OtbmReader::inspectFileHeader(const QString &path) const
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {{"success", false}, {"error", QStringLiteral("Cannot open map: %1").arg(path)}};
    // Read only the fixed root header, including possible escaped bytes.
    const QByteArray bytes = file.read(64);
    QByteArray header;
    if (bytes.size() >= 6
        && (bytes.left(4) == QByteArrayLiteral("OTBM") || bytes.left(4) == QByteArray(4, '\0'))
        && static_cast<uint8_t>(bytes.at(4)) == 0xfe) {
        int offset = 5;
        while (header.size() < 17 && offset < bytes.size()) {
            uint8_t value = static_cast<uint8_t>(bytes.at(offset++));
            if (value == 0xfd) {
                if (offset == bytes.size()) break;
                value = static_cast<uint8_t>(bytes.at(offset++));
            } else if (value == 0xfe || value == 0xff) break;
            header.append(static_cast<char>(value));
        }
    }
    if (header.size() != 17 || header.at(0) != 0)
        return {{"success", false}, {"error", QStringLiteral("Invalid OTBM root header")}};
    const auto u32 = [&header](int offset) {
        quint32 value = 0;
        for (int i = 0; i < 4; ++i)
            value |= quint32(static_cast<uint8_t>(header.at(offset + i))) << (8 * i);
        return value;
    };
    const quint32 version = u32(1);
    if (version > static_cast<quint32>(OtbmVersion::V6))
        return {{"success", false}, {"error", QStringLiteral("Unsupported OTBM version: %1").arg(version)}};
    const bool canary = version >= static_cast<quint32>(OtbmVersion::V5);
    return {{"success", true}, {"otbmVersion", version},
            {"otbItemsMajor", u32(9)}, {"otbItemsMinor", u32(13)},
            {"canary", canary},
            {"clientVersion", canary ? kCanaryClientVersion : clientVersionForItemsMinor(u32(13))}};
}

bool OtbmReader::loadFile(const QString &path)
{
    LoadProfile::Scope timing(QStringLiteral("otbm"));
    m_loadingProgress = 0;
    emit loadingProgressChanged();
    if (!m_loading) {
        m_loading = true;
        emit loadingChanged();
    }
    reportLoadingProgress(0, QStringLiteral("Opening map..."));
    reset();

    {
        NodeStreamReader stream;
        BinaryNode root;

        if (!stream.open(path,
                         {QByteArrayLiteral("OTBM"), QByteArray(4, '\0')},
                         root,
                         [this](double progress) {
                             reportLoadingProgress(2 + static_cast<int>(progress * 56.0),
                                                   QStringLiteral("Reading map tiles..."));
                         },
                         [this] { return loadCancelled(); })) {
            return abortLoad(stream.errorString());
        }

        reportLoadingProgress(2, QStringLiteral("Reading map header..."));
        if (!parseRootHeader(root)) {
            return abortLoad(m_errorString);
        }

        BinaryNode mapData;
        const auto mapDataStatus = stream.nextChild(mapData);
        if (mapDataStatus == NodeStreamReader::ChildStatus::Error) {
            return abortLoad(stream.errorString());
        }
        if (mapDataStatus == NodeStreamReader::ChildStatus::End) {
            return abortLoad(QStringLiteral("Missing MapData node in the OTBM file"));
        }

        reportLoadingProgress(3, QStringLiteral("Reading map tiles..."));
        if (!parseMapData(stream, mapData)) {
            return abortLoad(m_errorString);
        }

        BinaryNode extraChild;
        const auto extraStatus = stream.nextChild(extraChild);
        if (extraStatus == NodeStreamReader::ChildStatus::Error) {
            return abortLoad(stream.errorString());
        }
        if (extraStatus == NodeStreamReader::ChildStatus::Child) {
            return abortLoad(QStringLiteral("Invalid number of MapData nodes in the OTBM file"));
        }

        if (!stream.finishRoot()) {
            return abortLoad(stream.errorString());
        }
    }

    reportLoadingProgress(59, QStringLiteral("Indexing map positions..."));
    m_posIndex.clear();
    m_posIndex.reserve(static_cast<int>(m_tiles.size()));
    qsizetype checkedTiles = 0;
    for (const OtbmTile &tile : m_tiles) {
        if ((checkedTiles & 0xFFF) == 0 && loadCancelled())
            return abortLoad(QStringLiteral("Loading cancelled"));
        const quint64 key = posKey3d(tile.x, tile.y, tile.z);
        if (!m_posIndex.insert(key, static_cast<int>(checkedTiles))) {
            return abortLoad(QStringLiteral("Duplicate tile at position %1, %2, %3")
                                 .arg(tile.x).arg(tile.y).arg(tile.z));
        }
        ++checkedTiles;
        if ((checkedTiles & 0xFFF) == 0 && !m_tiles.empty()) {
            reportLoadingProgress(59 + static_cast<int>(5.0 * checkedTiles / m_tiles.size()),
                                  QStringLiteral("Indexing map positions..."));
        }
    }

    // Spawn and house XML files are optional sidecars and never block map loading.
    reportLoadingProgress(68, QStringLiteral("Loading spawn data..."));
    if (loadCancelled()) return abortLoad(QStringLiteral("Loading cancelled"));
    loadSpawnsXml(path);
    reportLoadingProgress(69, QStringLiteral("Loading zone data..."));
    if (isCanaryFormat()) loadNpcXml(path);
    loadZonesXml(path);
    reportLoadingProgress(70, QStringLiteral("Loading house data..."));
    loadHousesXml(path);

    invalidateZoneIndex();
    m_loaded = true;
    m_filePath = path;
    LoadProfile::record(QStringLiteral("map_counts"), -1,
        QStringLiteral("tiles=%1 items=%2").arg(m_tiles.size()).arg(m_itemCount));
    emit filePathChanged();
    setDirty(false);
    reportLoadingProgress(72, QStringLiteral("Preparing map view..."));
    emit loadedChanged();
    reportLoadingProgress(76, QStringLiteral("Map data loaded..."));
    return true;
}

bool OtbmReader::loadFileDetached(
    const QString &path, std::function<void(int, const QString &)> progress,
    std::function<bool()> cancelled)
{
    m_detachedLoading = true;
    m_detachedProgress = std::move(progress);
    m_detachedCancelled = std::move(cancelled);
    const bool result = loadFile(path);
    m_detachedProgress = {};
    m_detachedCancelled = {};
    m_detachedLoading = false;
    return result;
}

bool OtbmReader::loadCancelled() const
{
    return m_detachedCancelled && m_detachedCancelled();
}

void OtbmReader::beginBackgroundLoad()
{
    m_backgroundLoading = true;
    m_loadingProgress = 0;
    emit loadingProgressChanged();
    if (!m_loading) {
        m_loading = true;
        emit loadingChanged();
    }
    m_errorString.clear();
    emit errorChanged();
    reportLoadingProgress(0, QStringLiteral("Opening map in background..."));
}

void OtbmReader::failBackgroundLoad(const QString &error)
{
    setError(error.isEmpty() ? QStringLiteral("Failed to load the OTBM file") : error);
    finishLoading(false);
}

bool OtbmReader::adoptLoadedState(OtbmReader &source)
{
    if (!source.m_loaded) return false;

    using std::swap;
    swap(m_tiles, source.m_tiles);
    invalidateZoneIndex();source.invalidateZoneIndex();
    swap(m_posIndex, source.m_posIndex);
    swap(m_undoStack, source.m_undoStack);
    swap(m_redoStack, source.m_redoStack);
    swap(m_lastAffected, source.m_lastAffected);
    swap(m_lastUndoStructural, source.m_lastUndoStructural);
    swap(m_undoBytes, source.m_undoBytes);
    swap(m_redoBytes, source.m_redoBytes);
    swap(m_undoGrouping, source.m_undoGrouping);
    swap(m_currentGroup, source.m_currentGroup);
    swap(m_groupRecorded, source.m_groupRecorded);
    swap(m_towns, source.m_towns);
    swap(m_waypoints, source.m_waypoints);
    swap(m_houses, source.m_houses);
    swap(m_otbmVersion, source.m_otbmVersion);
    swap(m_numberedZonesEnabled, source.m_numberedZonesEnabled);
    swap(m_itemTypes, source.m_itemTypes);
    swap(m_width, source.m_width);
    swap(m_height, source.m_height);
    swap(m_otbItemsMajor, source.m_otbItemsMajor);
    swap(m_otbItemsMinor, source.m_otbItemsMinor);
    swap(m_description, source.m_description);
    swap(m_descriptionOriginal, source.m_descriptionOriginal);
    swap(m_spawnFileOriginal, source.m_spawnFileOriginal);
    swap(m_houseFileOriginal, source.m_houseFileOriginal);
    swap(m_spawnFile, source.m_spawnFile);
    swap(m_houseFile, source.m_houseFile);
    swap(m_canary, source.m_canary);
    swap(m_zoneNames, source.m_zoneNames);
    swap(m_zoneNamesLoaded, source.m_zoneNamesLoaded);
    swap(m_spawnsXmlLoaded, source.m_spawnsXmlLoaded);
    swap(m_housesXmlLoaded, source.m_housesXmlLoaded);
    swap(m_spawnsModified, source.m_spawnsModified);
    swap(m_housesModified, source.m_housesModified);
    swap(m_itemCount, source.m_itemCount);
    swap(m_loaded, source.m_loaded);
    swap(m_dirty, source.m_dirty);
    swap(m_filePath, source.m_filePath);

    swap(m_errorString, source.m_errorString);
    emit errorChanged();
    emit filePathChanged();
    emit dirtyChanged();
    const bool loadedDirty = m_dirty;
    emit mapChanged();
    setDirty(loadedDirty);
    reportLoadingProgress(78, QStringLiteral("Map data loaded..."));
    emit loadedChanged();
    return true;
}

void OtbmReader::applyClientVersions(int clientVersion, int otbMajor, int otbMinor)
{
    Q_UNUSED(clientVersion);

    // Refresh the selected item definitions without converting the map format.
    // Save/Save As/Save All call this for existing legacy documents as well.
    if (otbMajor > 0) m_otbItemsMajor = static_cast<uint32_t>(otbMajor);
    if (otbMinor > 0) m_otbItemsMinor = static_cast<uint32_t>(otbMinor);
}

bool OtbmReader::setMapProperties(const QString &description,
                                  int width, int height,
                                  const QString &spawnFile,
                                  const QString &houseFile)
{
    if (!m_loaded) {
        setError(QStringLiteral("No loaded map to edit"));
        return false;
    }
    if (width < 256 || width > 65535 || height < 256 || height > 65535) {
        setError(QStringLiteral("Map dimensions must be between 256 and 65535"));
        return false;
    }

    auto normalizeSidecar = [](const QString &name, QString &normalized) {
        const QString trimmed = name.trimmed();
        if (trimmed.isEmpty()) {
            normalized.clear();
            return true;
        }
        const QString clean = QDir::cleanPath(
            QString(trimmed).replace(QLatin1Char('\\'), QLatin1Char('/')));
        if (QDir::isAbsolutePath(clean) || clean == QLatin1String("..")
            || clean.startsWith(QLatin1String("../"))) {
            return false;
        }
        normalized = clean;
        return true;
    };

    QString normalizedSpawn;
    QString normalizedHouse;
    if (!normalizeSidecar(spawnFile, normalizedSpawn)
        || !normalizeSidecar(houseFile, normalizedHouse)) {
        setError(QStringLiteral("Spawn and house files must be relative to the map"));
        return false;
    }
    if (!normalizedSpawn.isEmpty() && !normalizedHouse.isEmpty()
        && normalizedSpawn.compare(normalizedHouse, Qt::CaseInsensitive) == 0) {
        setError(QStringLiteral("Spawn and house files must use different names"));
        return false;
    }

    const QString normalizedDescription =
        QString(description).replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    if (m_description == normalizedDescription
        && m_width == static_cast<uint16_t>(width)
        && m_height == static_cast<uint16_t>(height)
        && m_spawnFile == normalizedSpawn
        && m_houseFile == normalizedHouse) {
        setError(QString());
        return true;
    }

    if (m_spawnFile != normalizedSpawn) m_spawnsModified = true;
    if (m_houseFile != normalizedHouse) m_housesModified = true;
    m_description = normalizedDescription;
    m_width = static_cast<uint16_t>(width);
    m_height = static_cast<uint16_t>(height);
    m_spawnFile = normalizedSpawn;
    m_houseFile = normalizedHouse;
    setError(QString());
    emit mapChanged();
    return true;
}

bool OtbmReader::newMap(int width, int height, int clientVersion,
                        int otbMajor, int otbMinor, int canaryMode)
{
    if (width <= 0 || height <= 0) return false;

    reset();
    m_width = static_cast<uint16_t>(std::clamp(width, 256, 65535));
    m_height = static_cast<uint16_t>(std::clamp(height, 256, 65535));
    // Choose the default only for a newly created map. Loaded documents keep
    // the format read from their header for their entire lifetime.
    const bool canary = canaryMode < 0 ? clientVersion == kCanaryClientVersion : canaryMode != 0;
    m_otbmVersion = static_cast<uint32_t>(canary
                                              ? OtbmVersion::V5 : OtbmVersion::V3);
    if (canary) {
        m_canary.npcXmlLoaded = true;
    }
    m_zoneNamesLoaded = true;
    applyClientVersions(clientVersion, otbMajor, otbMinor);
    m_description = QStringLiteral("Saved with Dewral Map Editor");
    m_spawnsXmlLoaded = true;
    m_housesXmlLoaded = true;

    m_loaded = true;
    emit loadedChanged();
    return true;
}

bool OtbmReader::parseRootHeader(BinaryNode &root)
{
    uint8_t nodeType = 0;
    if (!root.getU8(nodeType)
        || static_cast<OtbmNode>(nodeType) != OtbmNode::RootHeader) {
        setError(QStringLiteral("Invalid OTBM root node"));
        return false;
    }

    if (!root.getU32(m_otbmVersion)
        || !root.getU16(m_width)
        || !root.getU16(m_height)
        || !root.getU32(m_otbItemsMajor)
        || !root.getU32(m_otbItemsMinor)) {
        setError(QStringLiteral("Corrupt OTBM header"));
        return false;
    }

    if (m_otbmVersion > static_cast<uint32_t>(OtbmVersion::V6)) {
        setError(QStringLiteral("Unsupported OTBM version: %1").arg(m_otbmVersion));
        return false;
    }
    if (root.bytesRemaining() != 0) {
        setError(QStringLiteral("Unsupported data in the OTBM header"));
        return false;
    }
    return true;
}

bool OtbmReader::parseMapData(NodeStreamReader &stream, BinaryNode &mapData)
{
    uint8_t mapNodeType = 0;
    if (!mapData.getU8(mapNodeType)
        || static_cast<OtbmNode>(mapNodeType) != OtbmNode::MapData) {
        setError(QStringLiteral("Invalid MapData node"));
        return false;
    }

    while (mapData.bytesRemaining() > 0) {
        uint8_t attrType = 0;
        if (!mapData.getU8(attrType)) {
            setError(QStringLiteral("Corrupt MapData attribute"));
            return false;
        }

        QString value;
        QByteArray original;
        switch (static_cast<OtbmAttribute>(attrType)) {
        case OtbmAttribute::Description:
            if (!mapData.getString(value, &original)) {
                setError(QStringLiteral("Corrupt map description in MapData"));
                return false;
            }
            if (!m_description.isEmpty()) m_description.append(QLatin1Char('\n'));
            if (!m_descriptionOriginal.isEmpty()) m_descriptionOriginal.append('\n');
            m_descriptionOriginal.append(original);
            m_description.append(value);
            break;
        case OtbmAttribute::ExtSpawnFile:
            if (!mapData.getString(m_spawnFile, &m_spawnFileOriginal)) {
                setError(QStringLiteral("Corrupt spawn file name in MapData"));
                return false;
            }
            break;
        case OtbmAttribute::ExtHouseFile:
            if (!mapData.getString(m_houseFile, &m_houseFileOriginal)) {
                setError(QStringLiteral("Corrupt house file name in MapData"));
                return false;
            }
            break;
        case OtbmAttribute::ExtSpawnNpcFile:
            if (!mapData.getString(m_canary.npcFile, &m_canary.npcFileOriginal)) {
                setError(QStringLiteral("Corrupt NPC file name in MapData"));
                return false;
            }
            break;
        case OtbmAttribute::ExtZoneFile:
            if (!mapData.getString(m_canary.zoneFile, &m_canary.zoneFileOriginal)) {
                setError(QStringLiteral("Corrupt zone file name in MapData"));
                return false;
            }
            break;
        default:
            setError(QStringLiteral("Unsupported MapData attribute: %1").arg(attrType));
            return false;
        }
    }

    BinaryNode child;
    while (true) {
        const auto status = stream.nextChild(child);
        if (status == NodeStreamReader::ChildStatus::End) break;
        if (status == NodeStreamReader::ChildStatus::Error) {
            setError(stream.errorString());
            return false;
        }
        uint8_t nodeType = 0;
        if (!child.getU8(nodeType)) {
            setError(QStringLiteral("Empty or corrupt node inside MapData"));
            return false;
        }

        switch (static_cast<OtbmNode>(nodeType)) {
        case OtbmNode::TileArea:
            if (!parseTileArea(stream, child)) return false;
            break;
        case OtbmNode::Towns:
            if (!parseTowns(stream, child)) return false;
            break;
        case OtbmNode::Waypoints:
            if (!parseWaypoints(stream, child)) return false;
            break;
        default:
            setError(QStringLiteral("Unsupported node in MapData: %1").arg(nodeType));
            return false;
        }
    }

    return true;
}

bool OtbmReader::parseTileArea(NodeStreamReader &stream, BinaryNode &area)
{
    uint16_t baseX = 0;
    uint16_t baseY = 0;
    uint8_t baseZ = 0;
    if (!area.getU16(baseX) || !area.getU16(baseY) || !area.getU8(baseZ)) {
        setError(QStringLiteral("Corrupt TileArea header"));
        return false;
    }
    if (baseZ > 15 || area.bytesRemaining() != 0) {
        setError(baseZ > 15 ? QStringLiteral("Invalid TileArea floor: %1").arg(baseZ)
                            : QStringLiteral("Unsupported data in TileArea"));
        return false;
    }

    BinaryNode tile;
    while (true) {
        if (loadCancelled()) {
            setError(QStringLiteral("Loading cancelled"));
            return false;
        }
        const auto status = stream.nextChild(tile);
        if (status == NodeStreamReader::ChildStatus::End) break;
        if (status == NodeStreamReader::ChildStatus::Error) {
            setError(stream.errorString());
            return false;
        }
        if (!parseTile(stream, tile, baseX, baseY, baseZ)) return false;
    }
    return true;
}

bool OtbmReader::parseTile(NodeStreamReader &stream, BinaryNode &tile, uint16_t baseX, uint16_t baseY, uint8_t baseZ)
{
    uint8_t nodeType = 0;
    if (!tile.getU8(nodeType)) {
        setError(QStringLiteral("Empty or corrupt tile node"));
        return false;
    }

    const bool isHouse = static_cast<OtbmNode>(nodeType) == OtbmNode::HouseTile;
    if (!isHouse && static_cast<OtbmNode>(nodeType) != OtbmNode::Tile) {
        setError(QStringLiteral("Unsupported node in TileArea: %1").arg(nodeType));
        return false;
    }

    uint8_t dx = 0;
    uint8_t dy = 0;
    if (!tile.getU8(dx) || !tile.getU8(dy)) {
        setError(QStringLiteral("Corrupt tile position in TileArea"));
        return false;
    }
    if (static_cast<uint32_t>(baseX) + dx > 65535u
        || static_cast<uint32_t>(baseY) + dy > 65535u) {
        setError(QStringLiteral("Tile position is outside the OTBM range"));
        return false;
    }

    OtbmTile result;
    result.x = static_cast<uint16_t>(baseX + dx);
    result.y = static_cast<uint16_t>(baseY + dy);
    result.z = baseZ;
    result.is_house = isHouse;

    if (isHouse && (!tile.getU32(result.house_id) || result.house_id == 0)) {
        setError(QStringLiteral("Corrupt house tile identifier"));
        return false;
    }

    while (tile.bytesRemaining() > 0) {
        uint8_t attrType = 0;
        if (!tile.getU8(attrType)) {
            setError(QStringLiteral("Corrupt tile attribute at %1, %2, %3")
                         .arg(result.x).arg(result.y).arg(result.z));
            return false;
        }

        if (static_cast<OtbmAttribute>(attrType) == OtbmAttribute::TileFlags) {
            if (!tile.getU32(result.flags)) {
                setError(QStringLiteral("Corrupt tile flags at %1, %2, %3")
                             .arg(result.x).arg(result.y).arg(result.z));
                return false;
            }
            // RME-ZONES extends TileFlags bit 0x40 with zero-terminated U16 IDs.
            if (result.flags & 0x40u) {
                m_numberedZonesEnabled = true;
                uint16_t id = 0;
                do {
                    if (!tile.getU16(id)) {
                        setError(QStringLiteral("Truncated zone IDs at %1, %2, %3")
                                     .arg(result.x).arg(result.y).arg(result.z));
                        return false;
                    }
                    result.zone_ids.add(id);
                } while (id != 0);
            }
            // The extension bit is derived at save time, never an ordinary flag.
            result.flags &= ~0x40u;
        } else if (static_cast<OtbmAttribute>(attrType) == OtbmAttribute::Item) {
            uint16_t serverId = 0;
            if (!tile.getU16(serverId) || serverId == 0) {
                setError(QStringLiteral("Corrupt compact item at tile %1, %2, %3")
                             .arg(result.x).arg(result.y).arg(result.z));
                return false;
            }
            OtbmMapItem ground;
            ground.server_id = serverId;
            ground.is_ground = true;
            result.items.push_back(std::move(ground));
        } else {
            setError(QStringLiteral("Unsupported tile attribute: %1").arg(attrType));
            return false;
        }
    }

    BinaryNode itemNode;
    while (true) {
        const auto status = stream.nextChild(itemNode);
        if (status == NodeStreamReader::ChildStatus::End) break;
        if (status == NodeStreamReader::ChildStatus::Error) {
            setError(stream.errorString());
            return false;
        }
        uint8_t itemType = 0;
        if (itemNode.getU8(itemType) && static_cast<OtbmNode>(itemType) == OtbmNode::TileZone) {
            // Canary: u16 count followed by u16 zone ids.
            uint16_t count = 0;
            if (!itemNode.getU16(count)) {
                setError(QStringLiteral("Corrupt zone node at tile %1, %2, %3")
                             .arg(result.x).arg(result.y).arg(result.z));
                return false;
            }
            for (uint16_t i = 0; i < count; ++i) {
                uint16_t id = 0;
                if (!itemNode.getU16(id) || id == 0) {
                    setError(QStringLiteral("Invalid zone id at tile %1, %2, %3")
                                 .arg(result.x).arg(result.y).arg(result.z));
                    return false;
                }
                result.zone_ids.add(id);
            }
            if (!stream.finishNode()) {
                setError(stream.errorString());
                return false;
            }
            m_numberedZonesEnabled = true;
            m_canary.tileZoneNodes = true;
            continue;
        }
        if (static_cast<OtbmNode>(itemType) != OtbmNode::Item) {
            setError(QStringLiteral("Invalid item node at tile %1, %2, %3")
                         .arg(result.x).arg(result.y).arg(result.z));
            return false;
        }
        OtbmMapItem item;
        if (!parseItem(stream, itemNode, item)) return false;
        result.items.push_back(std::move(item));
    }

    result.items.shrink_to_fit();
    for (const OtbmMapItem &item : result.items) m_itemCount += countItems(item);
    m_tiles.push_back(std::move(result));
    return true;
}

bool OtbmReader::parseItem(NodeStreamReader &stream, BinaryNode &itemNode, OtbmMapItem &item)
{

    if (!itemNode.getU16(item.server_id) || item.server_id == 0) {
        setError(QStringLiteral("Corrupt OTBM item identifier"));
        return false;
    }

    item = makeItem(item.server_id);
    // In modern OTBM the absence of COUNT means subtype zero, whereas a
    // newly painted stack/splash starts at one.
    if (m_itemTypes.subtype.test(item.server_id)) item.count = 0;
    if (m_otbmVersion == static_cast<uint32_t>(OtbmVersion::V1)) {
        if (!m_itemTypes.known.test(item.server_id)) {
            setError(QStringLiteral("Reading item %1 in OTBM 1 requires matching items.otb definitions")
                         .arg(item.server_id));
            return false;
        }
        if (m_itemTypes.subtype.test(item.server_id)) {
            uint8_t subtype = 0;
            if (!itemNode.getU8(subtype)) {
                setError(QStringLiteral("Missing OTBM 1 subtype of item %1").arg(item.server_id));
                return false;
            }
            item.count = subtype;
            item.has_subtype_attribute = true;
        }
    }

    while (itemNode.bytesRemaining() > 0) {
        uint8_t attrType = 0;
        if (!itemNode.getU8(attrType)) {
            setError(QStringLiteral("Corrupt attribute of item %1").arg(item.server_id));
            return false;
        }
        if (!readItemAttribute(itemNode, static_cast<OtbmAttribute>(attrType), item)) {
            setError(QStringLiteral("Unsupported or corrupt attribute %1 of item %2")
                         .arg(attrType).arg(item.server_id));
            return false;
        }
    }

    BinaryNode childNode;
    while (true) {
        const auto status = stream.nextChild(childNode);
        if (status == NodeStreamReader::ChildStatus::End) break;
        if (status == NodeStreamReader::ChildStatus::Error) {
            setError(stream.errorString());
            return false;
        }
        uint8_t childType = 0;
        if (!childNode.getU8(childType)
            || static_cast<OtbmNode>(childType) != OtbmNode::Item) {
            setError(QStringLiteral("Invalid node inside item %1")
                         .arg(item.server_id));
            return false;
        }
        OtbmMapItem child;
        if (!parseItem(stream, childNode, child)) return false;
        item.ensureChildren().push_back(std::move(child));
    }

    return true;
}

bool OtbmReader::parseTowns(NodeStreamReader &stream, BinaryNode &townsNode)
{
    if (townsNode.bytesRemaining() != 0) {
        setError(QStringLiteral("Unsupported data in the Towns node"));
        return false;
    }
    QSet<uint32_t> townIds;
    BinaryNode townNode;
    while (true) {
        const auto status = stream.nextChild(townNode);
        if (status == NodeStreamReader::ChildStatus::End) break;
        if (status == NodeStreamReader::ChildStatus::Error) {
            setError(stream.errorString());
            return false;
        }
        uint8_t nodeType = 0;
        if (!townNode.getU8(nodeType)
            || static_cast<OtbmNode>(nodeType) != OtbmNode::Town) {
            setError(QStringLiteral("Invalid node inside Towns"));
            return false;
        }

        OtbmTown town;
        if (!townNode.getU32(town.id) || town.id == 0 || !townNode.getString(town.name, &town.name_original)
            || !townNode.getU16(town.temple_x) || !townNode.getU16(town.temple_y)
            || !townNode.getU8(town.temple_z)) {
            setError(QStringLiteral("Corrupt town entry in OTBM"));
            return false;
        }
        if (town.temple_z > 15 || townNode.bytesRemaining() != 0 || townIds.contains(town.id)) {
            setError(townIds.contains(town.id)
                         ? QStringLiteral("Duplicate town identifier: %1").arg(town.id)
                         : QStringLiteral("Invalid or unsupported data for town %1")
                               .arg(town.id));
            return false;
        }
        if (!stream.finishNode()) {
            setError(stream.errorString());
            return false;
        }
        townIds.insert(town.id);
        m_towns.push_back(std::move(town));
    }
    return true;
}

bool OtbmReader::parseWaypoints(NodeStreamReader &stream, BinaryNode &waypointsNode)
{
    if (waypointsNode.bytesRemaining() != 0) {
        setError(QStringLiteral("Unsupported data in the Waypoints node"));
        return false;
    }
    BinaryNode wpNode;
    while (true) {
        const auto status = stream.nextChild(wpNode);
        if (status == NodeStreamReader::ChildStatus::End) break;
        if (status == NodeStreamReader::ChildStatus::Error) {
            setError(stream.errorString());
            return false;
        }
        uint8_t nodeType = 0;
        if (!wpNode.getU8(nodeType)
            || static_cast<OtbmNode>(nodeType) != OtbmNode::Waypoint) {
            setError(QStringLiteral("Invalid node inside Waypoints"));
            return false;
        }

        OtbmWaypoint wp;
        if (!wpNode.getString(wp.name, &wp.name_original) || !wpNode.getU16(wp.x) || !wpNode.getU16(wp.y)
            || !wpNode.getU8(wp.z)) {
            setError(QStringLiteral("Corrupt waypoint in OTBM"));
            return false;
        }
        if (wp.z > 15 || wpNode.bytesRemaining() != 0) {
            setError(QStringLiteral("Invalid or unsupported data for waypoint '%1'")
                         .arg(wp.name));
            return false;
        }
        if (!stream.finishNode()) {
            setError(stream.errorString());
            return false;
        }
        m_waypoints.push_back(std::move(wp));
    }
    return true;
}

int OtbmReader::countItems(const OtbmMapItem &item) const
{
    int total = 1;
    for (const OtbmMapItem &child : item.childItems()) {
        total += countItems(child);
    }
    return total;
}

void OtbmReader::rebuildPosIndex()
{
    m_posIndex.clear();
    m_posIndex.reserve(static_cast<int>(m_tiles.size()));
    for (int i = 0; i < static_cast<int>(m_tiles.size()); ++i) {
        const OtbmTile &t = m_tiles[static_cast<size_t>(i)];
        m_posIndex.insert(posKey3d(t.x, t.y, t.z), i);
    }
}

const OtbmTile *OtbmReader::tileAt(int x, int y, int z) const
{
    auto it = m_posIndex.find(posKey3d(x, y, z));
    if (it == m_posIndex.end()) return nullptr;
    return &m_tiles[static_cast<size_t>(it.value())];
}

OtbmMapItem OtbmReader::makeItem(uint16_t serverId) const
{
    OtbmMapItem item;
    item.server_id = serverId;
    item.count = m_itemTypes.fluidContainers.test(serverId) ? 0 : 1;
    item.has_subtype_attribute = m_itemTypes.subtype.test(serverId);
    return item;
}

bool OtbmReader::addItem(int x, int y, int z, uint16_t serverId)
{
    if (serverId == 0 || !validPosition(x, y, z)) {
        return false;
    }

    OtbmMapItem item = makeItem(serverId);

    auto it = m_posIndex.find(posKey3d(x, y, z));
    if (it != m_posIndex.end()) {
        OtbmTile &tile = m_tiles[static_cast<size_t>(it.value())];
        item.is_ground = tile.items.empty();
        tile.items.push_back(item);
    } else {

        OtbmTile tile;
        tile.x = static_cast<uint16_t>(x);
        tile.y = static_cast<uint16_t>(y);
        tile.z = static_cast<uint8_t>(z);
        item.is_ground = true;
        tile.items.push_back(item);
        m_posIndex.insert(posKey3d(x, y, z), static_cast<int>(m_tiles.size()));
        m_tiles.push_back(std::move(tile));
    }

    m_itemCount += 1;
    emit mapChanged();
    return true;
}

bool OtbmReader::placeItem(int x, int y, int z, uint16_t serverId,
                           int index, bool replace, bool isGround)
{
    OtbmMapItem item = makeItem(serverId);
    return placeItem(x, y, z, item, index, replace, isGround);
}

bool OtbmReader::placeItem(int x, int y, int z, const OtbmMapItem &src,
                           int index, bool replace, bool isGround)
{
    if (src.server_id == 0 || !validPosition(x, y, z)) {
        return false;
    }

    recordTile(x, y, z);

    OtbmMapItem item = src;
    if (!item.has_subtype_attribute && m_itemTypes.subtype.test(item.server_id)) {
        if (item.count == 1 && m_itemTypes.fluidContainers.test(item.server_id)) item.count = 0;
        item.has_subtype_attribute = true;
    }
    item.is_ground = isGround;

    const int nodes = countItems(item);

    auto it = m_posIndex.find(posKey3d(x, y, z));
    if (it != m_posIndex.end()) {
        OtbmTile &tile = m_tiles[static_cast<size_t>(it.value())];
        if (replace && index >= 0 && index < static_cast<int>(tile.items.size())) {
            m_itemCount += nodes - countItems(tile.items[static_cast<size_t>(index)]);
            tile.items[static_cast<size_t>(index)] = std::move(item);
        } else {
            const int at = std::clamp(index, 0, static_cast<int>(tile.items.size()));
            tile.items.insert(tile.items.begin() + at, std::move(item));
            m_itemCount += nodes;
        }
    } else {

        OtbmTile tile;
        tile.x = static_cast<uint16_t>(x);
        tile.y = static_cast<uint16_t>(y);
        tile.z = static_cast<uint8_t>(z);
        tile.items.push_back(std::move(item));
        m_posIndex.insert(posKey3d(x, y, z), static_cast<int>(m_tiles.size()));
        m_tiles.push_back(std::move(tile));
        m_itemCount += nodes;
    }

    if (!m_undoGrouping) emit mapChanged();
    return true;
}

namespace {

int countMatches(const OtbmMapItem &item, uint16_t sid)
{
    int n = (item.server_id == sid) ? 1 : 0;
    for (const OtbmMapItem &child : item.childItems()) n += countMatches(child, sid);
    return n;
}

template <typename ItemContainer>
int countMatches(const ItemContainer &items, uint16_t sid)
{
    int n = 0;
    for (const OtbmMapItem &item : items) n += countMatches(item, sid);
    return n;
}

template <typename ItemContainer>
bool hasMatch(const ItemContainer &items, uint16_t sid)
{
    for (const OtbmMapItem &item : items) {
        if (item.server_id == sid) return true;
        if (hasMatch(item.childItems(), sid)) return true;
    }
    return false;
}

template <typename ItemContainer>
int replaceMatches(ItemContainer &items, uint16_t fromId, uint16_t toId)
{
    int n = 0;
    for (OtbmMapItem &item : items) {

        if (item.server_id == fromId) { item.server_id = toId; ++n; }
        if (item.children()) n += replaceMatches(*item.children(), fromId, toId);
    }
    return n;
}

template <typename ItemContainer>
bool hasAnyMatch(const ItemContainer &items, const QHash<uint16_t, uint16_t> &replacements)
{
    for (const OtbmMapItem &item : items) {
        const auto match = replacements.constFind(item.server_id);
        if (match != replacements.constEnd() && match.value() != 0 && match.value() != item.server_id)
            return true;
        if (hasAnyMatch(item.childItems(), replacements)) return true;
    }
    return false;
}

template <typename ItemContainer>
int replaceMatchesByMap(ItemContainer &items, const QHash<uint16_t, uint16_t> &replacements)
{
    int replaced = 0;
    for (OtbmMapItem &item : items) {
        const auto match = replacements.constFind(item.server_id);
        if (match != replacements.constEnd() && match.value() != 0 && match.value() != item.server_id) {
            item.server_id = match.value();
            ++replaced;
        }
        if (item.children()) replaced += replaceMatchesByMap(*item.children(), replacements);
    }
    return replaced;
}

int countNodes(const OtbmMapItem &item)
{
    int total = 1;
    for (const OtbmMapItem &child : item.childItems()) total += countNodes(child);
    return total;
}

template <typename ItemContainer>
int removeMatches(ItemContainer &items, const std::vector<uint16_t> &ids,
                  int &removedNodes)
{
    int n = 0;
    for (auto it = items.begin(); it != items.end(); ) {
        if (std::find(ids.begin(), ids.end(), it->server_id) != ids.end()) {
            ++n;
            removedNodes += countNodes(*it);
            it = items.erase(it);
        } else {
            if (it->children()) n += removeMatches(*it->children(), ids, removedNodes);
            ++it;
        }
    }
    return n;
}

}

int OtbmReader::replaceItemsById(int x, int y, int z, uint16_t fromId, uint16_t toId)
{
    if (fromId == 0 || toId == 0 || fromId == toId) return 0;
    auto it = m_posIndex.find(posKey3d(x, y, z));
    if (it == m_posIndex.end()) return 0;
    OtbmTile &tile = m_tiles[static_cast<size_t>(it.value())];

    if (!hasMatch(tile.items, fromId)) return 0;

    recordTile(x, y, z);
    const int n = replaceMatches(tile.items, fromId, toId);
    if (!m_undoGrouping) emit mapChanged();
    return n;
}

int OtbmReader::replaceItemsByMap(int x, int y, int z, const QHash<uint16_t, uint16_t> &replacements)
{
    if (replacements.isEmpty()) return 0;
    auto it = m_posIndex.find(posKey3d(x, y, z));
    if (it == m_posIndex.end()) return 0;
    OtbmTile &tile = m_tiles[static_cast<size_t>(it.value())];

    if (!hasAnyMatch(tile.items, replacements)) return 0;

    recordTile(x, y, z);
    const int replaced = replaceMatchesByMap(tile.items, replacements);
    if (!m_undoGrouping) emit mapChanged();
    return replaced;
}

OtbmTile *OtbmReader::getOrCreateTileRaw(int x, int y, int z)
{
    if (!validPosition(x, y, z)) return nullptr;
    const quint64 key = posKey3d(x, y, z);
    auto it = m_posIndex.find(key);
    if (it != m_posIndex.end()) return &m_tiles[static_cast<size_t>(it.value())];

    OtbmTile tile;
    tile.x = static_cast<uint16_t>(x);
    tile.y = static_cast<uint16_t>(y);
    tile.z = static_cast<uint8_t>(z);
    m_posIndex.insert(key, static_cast<int>(m_tiles.size()));
    m_tiles.push_back(std::move(tile));
    return &m_tiles.back();
}

OtbmTile *OtbmReader::tileForSpawnEdit(int x, int y, int z)
{
    if (!validPosition(x, y, z)) return nullptr;
    recordTile(x, y, z);
    return getOrCreateTileRaw(x, y, z);
}

namespace {

bool requiredXmlInt(const QXmlStreamAttributes &attributes, QLatin1StringView name,
                    int &value)
{
    const QStringView text = attributes.value(name);
    if (text.isNull()) return false;
    bool ok = false;
    value = text.toInt(&ok);
    return ok;
}

bool optionalXmlInt(const QXmlStreamAttributes &attributes, QLatin1StringView name,
                    int defaultValue, int &value)
{
    const QStringView text = attributes.value(name);
    if (text.isNull()) {
        value = defaultValue;
        return true;
    }
    bool ok = false;
    value = text.toInt(&ok);
    return ok;
}

bool optionalXmlBool(const QXmlStreamAttributes &attributes, QLatin1StringView name,
                     bool defaultValue, bool &value)
{
    const QStringView text = attributes.value(name);
    if (text.isNull()) {
        value = defaultValue;
        return true;
    }
    if (text.compare(QLatin1String("1")) == 0
        || text.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0) {
        value = true;
        return true;
    }
    if (text.compare(QLatin1String("0")) == 0
        || text.compare(QLatin1String("false"), Qt::CaseInsensitive) == 0) {
        value = false;
        return true;
    }
    return false;
}

}

bool OtbmReader::loadSpawnsXml(const QString &mapPath)
{
    m_spawnsXmlLoaded = m_spawnFile.isEmpty();
    if (m_spawnFile.isEmpty()) return true;
    const QString path = QFileInfo(mapPath).dir().filePath(m_spawnFile);
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        m_spawnsXmlLoaded = !QFileInfo::exists(path);
        setError(m_errorString + (m_errorString.isEmpty() ? QString() : QStringLiteral("\n"))
                 + QStringLiteral("Cannot read XML file: %1 (%2)").arg(path, f.errorString()));
        return false;
    }

    struct ParsedSpawn { int x, y, z, radius; };
    struct ParsedCreature { int x, y, z, spawnTime, direction; QString name; bool npc; };
    std::vector<ParsedSpawn> spawns;
    std::vector<ParsedCreature> creatures;
    QHash<quint64, int> spawnByPosition;
    QHash<quint64, int> creatureByPosition;
    QHash<quint64, QVector<OtbmSpawnAlternative>> choices;

    QXmlStreamReader xml(&f);
    auto fail = [this, &path](const QString &message) {
        setError(m_errorString + (m_errorString.isEmpty() ? QString() : QStringLiteral("\n"))
                 + QStringLiteral("Cannot load %1: %2").arg(path, message));
        return false;
    };

    // Classic RME: <spawns><spawn>. Canary: <monsters><monster> holding
    // <monster> entries (NPCs live in their own -npc.xml file).
    if (!xml.readNextStartElement()
        || (xml.name() != QLatin1String("spawns") && xml.name() != QLatin1String("monsters")))
        return fail(QStringLiteral("Invalid root element in spawns.xml"));
    const QString areaElement = xml.name() == QLatin1String("monsters")
        ? QStringLiteral("monster") : QStringLiteral("spawn");

    while (xml.readNextStartElement()) {
        if (xml.name() != areaElement)
            return fail(QStringLiteral("Unsupported element in spawns.xml"));

        const QXmlStreamAttributes spawnAttributes = xml.attributes();
        int cx = 0, cy = 0, cz = 0, radius = 0;
        if (!requiredXmlInt(spawnAttributes, QLatin1String("centerx"), cx)
            || !requiredXmlInt(spawnAttributes, QLatin1String("centery"), cy)
            || !requiredXmlInt(spawnAttributes, QLatin1String("centerz"), cz)
            || !requiredXmlInt(spawnAttributes, QLatin1String("radius"), radius)) {
            return fail(QStringLiteral("Missing or invalid spawn data"));
        }
        if (cx < 0 || cx > 65535 || cy < 0 || cy > 65535 || cz < 0 || cz > 15
            || radius < 1 || radius > 65535) {
            return fail(QStringLiteral("Spawn position or radius is out of range"));
        }
        const quint64 spawnKey = posKey3d(cx, cy, cz);
        const auto existingSpawn = spawnByPosition.constFind(spawnKey);
        if (existingSpawn != spawnByPosition.constEnd()
            && spawns[static_cast<size_t>(existingSpawn.value())].radius != radius) {
            return fail(QStringLiteral("Duplicate spawn center with a different radius"));
        }
        if (existingSpawn == spawnByPosition.constEnd()) {
            spawnByPosition.insert(spawnKey, static_cast<int>(spawns.size()));
            spawns.push_back({cx, cy, cz, radius});
        }

        while (xml.readNextStartElement()) {
            const bool isNpc = xml.name() == QLatin1String("npc");
            if (!isNpc && xml.name() != QLatin1String("monster"))
                return fail(QStringLiteral("Unsupported element inside a spawn"));

            const QXmlStreamAttributes creatureAttributes = xml.attributes();
            int dx = 0, dy = 0, spawnTime = 60, direction = 0;
            const QString name = creatureAttributes.value(QLatin1String("name")).toString();
            if (name.isEmpty()
                || !requiredXmlInt(creatureAttributes, QLatin1String("x"), dx)
                || !requiredXmlInt(creatureAttributes, QLatin1String("y"), dy)
                || !optionalXmlInt(creatureAttributes, QLatin1String("spawntime"), 60,
                                   spawnTime)
                || !optionalXmlInt(creatureAttributes, QLatin1String("direction"), 0, direction)
                || spawnTime < 0 || direction < 0 || direction > 3) {
                return fail(QStringLiteral("Missing or invalid monster/NPC data"));
            }
            if (spawnTime == 0) spawnTime = 60;
            const qint64 creatureX = static_cast<qint64>(cx) + dx;
            const qint64 creatureY = static_cast<qint64>(cy) + dy;
            if (creatureX < 0 || creatureX > 65535 || creatureY < 0 || creatureY > 65535)
                return fail(QStringLiteral("Monster/NPC position is out of range"));

            const int creatureXi = static_cast<int>(creatureX);
            const int creatureYi = static_cast<int>(creatureY);
            ParsedSpawn &parent = spawns[static_cast<size_t>(spawnByPosition.value(spawnKey))];
            parent.radius = std::max({parent.radius, std::abs(dx), std::abs(dy)});
            const quint64 creatureKey = posKey3d(creatureXi, creatureYi, cz);
            bool weightOk = true;
            const uint32_t weight = creatureAttributes.hasAttribute(QLatin1String("weight"))
                ? creatureAttributes.value(QLatin1String("weight")).toUInt(&weightOk) : 1u;
            if (!weightOk) return fail(QStringLiteral("Invalid monster weight"));
            if (isCanaryFormat() && !isNpc) choices[creatureKey].push_back({name, spawnTime, direction, weight});
            const auto existingCreature = creatureByPosition.constFind(creatureKey);
            if (existingCreature != creatureByPosition.constEnd()) {
                const ParsedCreature &old = creatures[static_cast<size_t>(existingCreature.value())];
                if (!(isCanaryFormat() && !isNpc && !old.npc)
                    && (old.name != name || old.spawnTime != spawnTime || old.npc != isNpc || old.direction != direction))
                    return fail(QStringLiteral("Conflicting monster/NPC entries on one tile"));
            } else {
                creatureByPosition.insert(creatureKey, static_cast<int>(creatures.size()));
                creatures.push_back({creatureXi, creatureYi, cz, spawnTime, direction, name, isNpc});
            }

            if (xml.readNextStartElement())
                return fail(QStringLiteral("A monster/NPC element cannot have children"));
        }
    }

    if (xml.hasError())
        return fail(QStringLiteral("Corrupt spawn XML: %1").arg(xml.errorString()));

    for (const ParsedSpawn &spawn : spawns) {
        OtbmTile *center = getOrCreateTileRaw(spawn.x, spawn.y, spawn.z);
        if (!center) return false;
        center->spawn_radius = spawn.radius;
    }
    for (const ParsedCreature &creature : creatures) {
        OtbmTile *tile = getOrCreateTileRaw(creature.x, creature.y, creature.z);
        if (!tile) return false;
        tile->creature_name = creature.name;
        tile->creature_spawntime = creature.spawnTime;
        tile->creature_is_npc = creature.npc;
        tile->creature_direction = static_cast<uint8_t>(creature.direction);
    }
    m_canary.monsterChoices = std::move(choices);
    m_spawnsXmlLoaded = true;
    return true;
}

bool OtbmReader::buildSpawnsXml(const QString &mapPath, QString &targetPath,
                                QByteArray &data)
{
    if (!m_spawnsXmlLoaded && m_spawnsModified) {
        setError(QStringLiteral("Cannot replace unread spawn XML. Correct the XML file and reload the map first: %1")
                     .arg(m_spawnFile));
        return false;
    }
    if (!m_spawnsXmlLoaded && !m_spawnsModified) {
        targetPath.clear();
        data.clear();
        return true;
    }
    const bool canary = isCanaryFormat();
    bool any = false;
    for (const OtbmTile &t : m_tiles)
        if (t.spawn_radius > 0 || (!t.creature_name.isEmpty() && !(canary && t.creature_is_npc))) { any = true; break; }

    if (m_spawnFile.isEmpty() && !any) {
        targetPath.clear();
        data.clear();
        return true;
    }
    if (m_spawnFile.isEmpty())
        m_spawnFile = QFileInfo(mapPath).completeBaseName()
            + (canary ? QStringLiteral("-monster.xml") : QStringLiteral("-spawn.xml"));

    targetPath = QFileInfo(mapPath).dir().filePath(m_spawnFile);
    data.clear();
    QBuffer buffer(&data);
    if (!buffer.open(QIODevice::WriteOnly)) {
        setError(QStringLiteral("Cannot prepare spawn data"));
        return false;
    }

    QXmlStreamWriter xml(&buffer);
    xml.setAutoFormatting(true);
    xml.setAutoFormattingIndent(-1);
    xml.writeStartDocument();
    xml.writeStartElement(canary ? QStringLiteral("monsters") : QStringLiteral("spawns"));

    QSet<quint64> emittedCreatures;
    std::vector<const OtbmTile *> creatures;
    for (const OtbmTile &tile : m_tiles)
        if (!tile.creature_name.isEmpty() && !(canary && tile.creature_is_npc))
            creatures.push_back(&tile);

    const auto startSpawn = [&xml, canary](int x, int y, int z, int radius) {
        xml.writeStartElement(canary ? QStringLiteral("monster") : QStringLiteral("spawn"));
        xml.writeAttribute(QStringLiteral("centerx"), QString::number(x));
        xml.writeAttribute(QStringLiteral("centery"), QString::number(y));
        xml.writeAttribute(QStringLiteral("centerz"), QString::number(z));
        xml.writeAttribute(QStringLiteral("radius"), QString::number(radius));
    };
    const auto emitCreature = [&](const OtbmTile &tile, const OtbmTile &center) {
        if (tile.creature_name.isEmpty() || (canary && tile.creature_is_npc) || tile.z != center.z
            || std::abs(int(tile.x) - center.x) > center.spawn_radius
            || std::abs(int(tile.y) - center.y) > center.spawn_radius) return;
        const quint64 key = posKey3d(tile.x, tile.y, tile.z);
        if (emittedCreatures.contains(key)) return;
        xml.writeStartElement(tile.creature_is_npc ? QStringLiteral("npc")
                                                  : QStringLiteral("monster"));
        xml.writeAttribute(QStringLiteral("name"), tile.creature_name);
        xml.writeAttribute(QStringLiteral("x"), QString::number(int(tile.x) - center.x));
        xml.writeAttribute(QStringLiteral("y"), QString::number(int(tile.y) - center.y));
        xml.writeAttribute(QStringLiteral("z"), QString::number(tile.z));
        xml.writeAttribute(QStringLiteral("spawntime"), QString::number(tile.creature_spawntime));
        if (tile.creature_direction != 0)
            xml.writeAttribute(QStringLiteral("direction"), QString::number(tile.creature_direction));
        const auto choices = m_canary.monsterChoices.value(key);
        if (canary && !tile.creature_is_npc)
            xml.writeAttribute(QStringLiteral("weight"), QString::number(choices.isEmpty() ? 1u : choices.front().weight));
        xml.writeEndElement();
        if (canary && !tile.creature_is_npc) for (int i = 1; i < choices.size(); ++i) {
            const auto &choice = choices[i];
            xml.writeStartElement(QStringLiteral("monster"));
            xml.writeAttribute(QStringLiteral("name"), choice.name);
            xml.writeAttribute(QStringLiteral("x"), QString::number(int(tile.x) - center.x));
            xml.writeAttribute(QStringLiteral("y"), QString::number(int(tile.y) - center.y));
            xml.writeAttribute(QStringLiteral("z"), QString::number(tile.z));
            xml.writeAttribute(QStringLiteral("spawntime"), QString::number(choice.spawnTime));
            xml.writeAttribute(QStringLiteral("direction"), QString::number(choice.direction));
            xml.writeAttribute(QStringLiteral("weight"), QString::number(choice.weight));
            xml.writeEndElement();
        }
        emittedCreatures.insert(key);
    };
    for (const OtbmTile &center : m_tiles) {
        if (center.spawn_radius <= 0) continue;
        startSpawn(center.x, center.y, center.z, center.spawn_radius);
        const qint64 diameter = qint64(center.spawn_radius) * 2 + 1;
        // Large imported areas must not scan billions of empty coordinates.
        if (diameter * diameter > static_cast<qint64>(creatures.size())) {
            for (const OtbmTile *creature : creatures) emitCreature(*creature, center);
        } else {
            for (int dy = -center.spawn_radius; dy <= center.spawn_radius; ++dy)
                for (int dx = -center.spawn_radius; dx <= center.spawn_radius; ++dx) {
                    const int x = int(center.x) + dx, y = int(center.y) + dy;
                    if (x < 0 || x > 65535 || y < 0 || y > 65535) continue;
                    const OtbmTile *creature = tileAt(x, y, center.z);
                    if (creature) emitCreature(*creature, center);
                }
        }
        xml.writeEndElement();
    }
    // A moved/pasted creature can be outside all existing spawn areas.
    // Persist it in its own area rather than silently dropping it on Save.
    for (const OtbmTile *creature : creatures) {
        if (emittedCreatures.contains(posKey3d(creature->x, creature->y, creature->z))) continue;
        OtbmTile center;
        center.x = creature->x; center.y = creature->y; center.z = creature->z;
        center.spawn_radius = 1;
        startSpawn(center.x, center.y, center.z, center.spawn_radius);
        emitCreature(*creature, center);
        xml.writeEndElement();
    }

    xml.writeEndElement();
    xml.writeEndDocument();
    if (xml.hasError()) {
        setError(QStringLiteral("Failed to build spawn XML: %1").arg(targetPath));
        return false;
    }
    return true;
}

bool OtbmReader::loadHousesXml(const QString &mapPath)
{
    m_housesXmlLoaded = m_houseFile.isEmpty();
    if (m_houseFile.isEmpty()) return true;
    const QString path = QFileInfo(mapPath).dir().filePath(m_houseFile);
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        m_housesXmlLoaded = !QFileInfo::exists(path);
        setError(m_errorString + (m_errorString.isEmpty() ? QString() : QStringLiteral("\n"))
                 + QStringLiteral("Cannot read XML file: %1 (%2)").arg(path, f.errorString()));
        return false;
    }

    QXmlStreamReader xml(&f);
    auto fail = [this, &path](const QString &message) {
        setError(m_errorString + (m_errorString.isEmpty() ? QString() : QStringLiteral("\n"))
                 + QStringLiteral("Cannot load %1: %2").arg(path, message));
        return false;
    };
    if (!xml.readNextStartElement() || xml.name() != QLatin1String("houses"))
        return fail(QStringLiteral("Invalid root element in houses.xml"));

    QSet<uint32_t> houseIds;
    std::vector<OtbmHouse> houses;
    while (xml.readNextStartElement()) {
        if (xml.name() != QLatin1String("house"))
            return fail(QStringLiteral("Unsupported element in houses.xml"));
        const QXmlStreamAttributes attributes = xml.attributes();
        OtbmHouse h;
        int id = 0;
        if (!requiredXmlInt(attributes, QLatin1String("houseid"), id)
            || !optionalXmlInt(attributes, QLatin1String("rent"), 0, h.rent)
            || !optionalXmlInt(attributes, QLatin1String("townid"), 0, h.townId)
            || !optionalXmlInt(attributes, QLatin1String("entryx"), 0, h.entryX)
            || !optionalXmlInt(attributes, QLatin1String("entryy"), 0, h.entryY)
            || !optionalXmlInt(attributes, QLatin1String("entryz"), 0, h.entryZ)
            || !optionalXmlBool(attributes, QLatin1String("guildhall"), false,
                                h.guildhall)
            || !optionalXmlInt(attributes, QLatin1String("clientid"), 0, h.clientId)
            || !optionalXmlInt(attributes, QLatin1String("beds"), -1, h.beds)
            || !optionalXmlInt(attributes, QLatin1String("size"), -1, h.size)) {
            return fail(QStringLiteral("Missing or invalid house data"));
        }
        if (id <= 0 || h.entryX < 0 || h.entryX > 65535 || h.entryY < 0
            || h.entryY > 65535 || h.entryZ < 0 || h.entryZ > 15 || h.rent < 0
            || h.townId < 0) {
            return fail(QStringLiteral("House data is outside the allowed range"));
        }
        h.id = static_cast<uint32_t>(id);
        if (houseIds.contains(h.id))
            return fail(QStringLiteral("Duplicate house identifier: %1").arg(h.id));
        houseIds.insert(h.id);
        h.name = attributes.value(QLatin1String("name")).toString();
        houses.push_back(std::move(h));

        if (xml.readNextStartElement())
            return fail(QStringLiteral("A house element cannot have children"));
    }

    if (xml.hasError())
        return fail(QStringLiteral("Corrupt house XML: %1").arg(xml.errorString()));

    m_houses = std::move(houses);
    m_housesXmlLoaded = true;
    return true;
}

bool OtbmReader::buildHousesXml(const QString &mapPath, QString &targetPath,
                                QByteArray &data)
{
    if (!m_housesXmlLoaded && m_housesModified) {
        setError(QStringLiteral("Cannot replace unread house XML. Correct the XML file and reload the map first: %1")
                     .arg(m_houseFile));
        return false;
    }
    if (!m_housesXmlLoaded && !m_housesModified) {
        targetPath.clear();
        data.clear();
        return true;
    }

    if (m_houseFile.isEmpty() && m_houses.empty()) {
        targetPath.clear();
        data.clear();
        return true;
    }
    if (m_houseFile.isEmpty())
        m_houseFile = QFileInfo(mapPath).completeBaseName() + QStringLiteral("-house.xml");

    QHash<uint32_t, int> sizes;
    for (const OtbmTile &t : m_tiles) {
        if (!t.is_house || t.house_id == 0) continue;
        bool wall = false, table = false;
        for (const auto &item : t.items) {
            wall = wall || m_itemTypes.walls.test(item.server_id);
            table = table || m_itemTypes.tables.test(item.server_id);
        }
        const bool door = !t.items.empty() && m_itemTypes.doors.test(t.items.back().server_id);
        if (!isCanaryFormat() || !wall || table || door) ++sizes[t.house_id];
    }

    targetPath = QFileInfo(mapPath).dir().filePath(m_houseFile);
    data.clear();
    QBuffer buffer(&data);
    if (!buffer.open(QIODevice::WriteOnly)) {
        setError(QStringLiteral("Cannot prepare house data"));
        return false;
    }

    QXmlStreamWriter xml(&buffer);
    xml.setAutoFormatting(true);
    xml.setAutoFormattingIndent(-1);
    xml.writeStartDocument();
    xml.writeStartElement(QStringLiteral("houses"));
    for (const OtbmHouse &h : m_houses) {
        xml.writeStartElement(QStringLiteral("house"));
        xml.writeAttribute(QStringLiteral("name"), h.name);
        xml.writeAttribute(QStringLiteral("houseid"), QString::number(h.id));
        xml.writeAttribute(QStringLiteral("entryx"), QString::number(h.entryX));
        xml.writeAttribute(QStringLiteral("entryy"), QString::number(h.entryY));
        xml.writeAttribute(QStringLiteral("entryz"), QString::number(h.entryZ));
        xml.writeAttribute(QStringLiteral("rent"), QString::number(h.rent));
        if (h.guildhall) xml.writeAttribute(QStringLiteral("guildhall"), QStringLiteral("1"));
        xml.writeAttribute(QStringLiteral("townid"), QString::number(h.townId));
        // Use Canary brush geometry when available; standalone readers retain
        // the source value until item classifications have been supplied.
        const int size = isCanaryFormat() && !m_itemTypes.houseGeometryKnown && h.size >= 0
            ? h.size : sizes.value(h.id, 0);
        xml.writeAttribute(QStringLiteral("size"), QString::number(size));
        if (h.clientId > 0) xml.writeAttribute(QStringLiteral("clientid"), QString::number(h.clientId));
        if (h.beds >= 0) xml.writeAttribute(QStringLiteral("beds"), QString::number(h.beds));
        xml.writeEndElement();
    }
    xml.writeEndElement();
    xml.writeEndDocument();
    if (xml.hasError()) {
        setError(QStringLiteral("Failed to build house XML: %1").arg(targetPath));
        return false;
    }
    return true;
}

// Canary -npc.xml: <npcs><npc centerx centery centerz radius><npc name x y z
// spawntime direction/></npc></npcs>. NPC areas are kept apart from monster
// spawns so both files round-trip.
bool OtbmReader::loadNpcXml(const QString &mapPath)
{
    m_canary.npcSpawnRadius.clear();
    m_canary.npcXmlLoaded = m_canary.npcFile.isEmpty();
    if (m_canary.npcFile.isEmpty()) return true;
    const QString path = QFileInfo(mapPath).dir().filePath(m_canary.npcFile);
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        m_canary.npcXmlLoaded = !QFileInfo::exists(path);
        setError(m_errorString + (m_errorString.isEmpty() ? QString() : QStringLiteral("\n"))
                 + QStringLiteral("Cannot read XML file: %1 (%2)").arg(path, f.errorString()));
        return false;
    }
    auto fail = [this, &path](const QString &message) {
        m_canary.npcSpawnRadius.clear();
        setError(m_errorString + (m_errorString.isEmpty() ? QString() : QStringLiteral("\n"))
                 + QStringLiteral("Cannot load %1: %2").arg(path, message));
        return false;
    };
    struct ParsedNpc { int x, y, z, spawnTime, direction; QString name; };
    std::vector<ParsedNpc> npcs;
    QHash<quint64, int> areas;
    QXmlStreamReader xml(&f);
    if (!xml.readNextStartElement() || xml.name() != QLatin1String("npcs"))
        return fail(QStringLiteral("Invalid root element in NPC XML"));
    while (xml.readNextStartElement()) {
        if (xml.name() != QLatin1String("npc"))
            return fail(QStringLiteral("Unsupported element in NPC XML"));
        const QXmlStreamAttributes a = xml.attributes();
        int cx = 0, cy = 0, cz = 0, radius = 0;
        if (!requiredXmlInt(a, QLatin1String("centerx"), cx)
            || !requiredXmlInt(a, QLatin1String("centery"), cy)
            || !requiredXmlInt(a, QLatin1String("centerz"), cz)
            || !requiredXmlInt(a, QLatin1String("radius"), radius)
            || !validPosition(cx, cy, cz) || radius < 1 || radius > 65535)
            return fail(QStringLiteral("Missing or invalid NPC spawn data"));
        int &stored = areas[posKey3d(cx, cy, cz)];
        stored = std::max(stored, radius);
        while (xml.readNextStartElement()) {
            if (xml.name() != QLatin1String("npc"))
                return fail(QStringLiteral("Unsupported element inside an NPC spawn"));
            const QXmlStreamAttributes c = xml.attributes();
            int dx = 0, dy = 0, spawnTime = 60, direction = 0;
            const QString name = c.value(QLatin1String("name")).toString();
            if (name.isEmpty()
                || !requiredXmlInt(c, QLatin1String("x"), dx)
                || !requiredXmlInt(c, QLatin1String("y"), dy)
                || !optionalXmlInt(c, QLatin1String("spawntime"), 60, spawnTime)
                || !optionalXmlInt(c, QLatin1String("direction"), 0, direction)
                || spawnTime < 0 || direction < 0 || direction > 3
                || !validPosition(cx + dx, cy + dy, cz))
                return fail(QStringLiteral("Missing or invalid NPC data"));
            stored = std::max({stored, std::abs(dx), std::abs(dy)});
            npcs.push_back({cx + dx, cy + dy, cz, spawnTime == 0 ? 60 : spawnTime, direction, name});
            if (xml.readNextStartElement())
                return fail(QStringLiteral("An NPC element cannot have children"));
        }
    }
    if (xml.hasError())
        return fail(QStringLiteral("Corrupt NPC XML: %1").arg(xml.errorString()));
    for (const ParsedNpc &npc : npcs) {
        const OtbmTile *existing = tileAt(npc.x, npc.y, npc.z);
        if (existing && !existing->creature_name.isEmpty()
            && (!existing->creature_is_npc || existing->creature_name != npc.name))
            return fail(QStringLiteral("NPC %1 shares tile %2, %3, %4 with another creature")
                            .arg(npc.name).arg(npc.x).arg(npc.y).arg(npc.z));
    }
    for (const ParsedNpc &npc : npcs) {
        OtbmTile *tile = getOrCreateTileRaw(npc.x, npc.y, npc.z);
        if (!tile) return false;
        tile->creature_name = npc.name;
        tile->creature_spawntime = npc.spawnTime;
        tile->creature_is_npc = true;
        tile->creature_direction = static_cast<uint8_t>(npc.direction);
    }
    for (auto it = areas.cbegin(); it != areas.cend(); ++it) {
        const auto key = it.key();
        getOrCreateTileRaw(int(key & 0xFFFFFF),int((key >> 24) & 0xFFFFFF),int(key >> 48));
    }
    m_canary.npcSpawnRadius = std::move(areas);
    m_canary.npcXmlLoaded = true;
    return true;
}

bool OtbmReader::buildNpcXml(const QString &mapPath, QString &targetPath, QByteArray &data)
{
    targetPath.clear();
    data.clear();
    if (!m_canary.npcXmlLoaded) {
        if (!m_canary.npcModified && !m_spawnsModified) return true;
        setError(QStringLiteral("Cannot replace unread NPC XML. Correct the XML file and reload the map first: %1")
                     .arg(m_canary.npcFile));
        return false;
    }
    std::vector<const OtbmTile *> npcs;
    for (const OtbmTile &tile : m_tiles)
        if (!tile.creature_name.isEmpty() && tile.creature_is_npc) npcs.push_back(&tile);
    if (m_canary.npcFile.isEmpty() && npcs.empty() && m_canary.npcSpawnRadius.isEmpty())
        return true;
    if (m_canary.npcFile.isEmpty())
        m_canary.npcFile = QFileInfo(mapPath).completeBaseName() + QStringLiteral("-npc.xml");
    targetPath = QFileInfo(mapPath).dir().filePath(m_canary.npcFile);

    QBuffer buffer(&data);
    if (!buffer.open(QIODevice::WriteOnly)) {
        setError(QStringLiteral("Cannot prepare NPC data"));
        return false;
    }
    QXmlStreamWriter xml(&buffer);
    xml.setAutoFormatting(true);
    xml.setAutoFormattingIndent(-1);
    xml.writeStartDocument();
    xml.writeStartElement(QStringLiteral("npcs"));
    QSet<quint64> emitted;
    const auto writeArea = [&](int cx, int cy, int cz, int radius, bool requireCenter) {
        std::vector<const OtbmTile *> members;
        bool centerMember = false;
        for (const OtbmTile *npc : npcs) {
            if (npc->z != cz || std::abs(int(npc->x) - cx) > radius
                || std::abs(int(npc->y) - cy) > radius) continue;
            const quint64 key = posKey3d(npc->x, npc->y, npc->z);
            if (emitted.contains(key)) continue;
            if (npc->x == cx && npc->y == cy) centerMember = true;
            members.push_back(npc);
        }
        if (requireCenter && !centerMember) return false;
        xml.writeStartElement(QStringLiteral("npc"));
        xml.writeAttribute(QStringLiteral("centerx"), QString::number(cx));
        xml.writeAttribute(QStringLiteral("centery"), QString::number(cy));
        xml.writeAttribute(QStringLiteral("centerz"), QString::number(cz));
        xml.writeAttribute(QStringLiteral("radius"), QString::number(radius));
        for (const OtbmTile *npc : members) {
            xml.writeStartElement(QStringLiteral("npc"));
            xml.writeAttribute(QStringLiteral("name"), npc->creature_name);
            xml.writeAttribute(QStringLiteral("x"), QString::number(int(npc->x) - cx));
            xml.writeAttribute(QStringLiteral("y"), QString::number(int(npc->y) - cy));
            xml.writeAttribute(QStringLiteral("z"), QString::number(npc->z));
            xml.writeAttribute(QStringLiteral("spawntime"), QString::number(npc->creature_spawntime));
            if (npc->creature_direction != 0)
                xml.writeAttribute(QStringLiteral("direction"), QString::number(npc->creature_direction));
            xml.writeEndElement();
            emitted.insert(posKey3d(npc->x, npc->y, npc->z));
        }
        xml.writeEndElement();
        return true;
    };
    // Areas centred on their NPC first, so the common one-NPC areas keep their
    // exact centre; then the wider areas; then NPCs placed outside any area.
    std::vector<std::pair<quint64, int>> areas;
    for (auto it = m_canary.npcSpawnRadius.cbegin(); it != m_canary.npcSpawnRadius.cend(); ++it)
        areas.emplace_back(it.key(), it.value());
    std::sort(areas.begin(), areas.end());
    const auto decode = [](quint64 key, int &x, int &y, int &z) {
        x = int(key & 0xFFFFFF); y = int((key >> 24) & 0xFFFFFF); z = int(key >> 48);
    };
    QSet<quint64> writtenAreas;
    for (bool centered : {true, false}) {
        for (const auto &area : areas) {
            if (writtenAreas.contains(area.first)) continue;
            int x = 0, y = 0, z = 0;
            decode(area.first, x, y, z);
            if (writeArea(x, y, z, area.second, centered))
                writtenAreas.insert(area.first);
        }
    }
    for (const OtbmTile *npc : npcs)
        if (!emitted.contains(posKey3d(npc->x, npc->y, npc->z)))
            writeArea(npc->x, npc->y, npc->z, 1, true);
    xml.writeEndElement();
    xml.writeEndDocument();
    if (xml.hasError()) {
        setError(QStringLiteral("Failed to build NPC XML: %1").arg(targetPath));
        return false;
    }
    return true;
}

static QString numberedZoneNamesFile(const QString &mapPath)
{
    const QFileInfo file(mapPath);
    return file.dir().filePath(file.completeBaseName() + QStringLiteral(".zones.xml"));
}

// Both formats use <zones><zone name="..." zoneid="N"/></zones>.
bool OtbmReader::loadZonesXml(const QString &mapPath)
{
    m_zoneNames.clear();
    m_zoneNamesLoaded = false;
    const bool canary = isCanaryFormat();
    if (canary && m_canary.zoneFile.isEmpty()) {
        m_zoneNamesLoaded = true;
        return true;
    }
    const QString path = canary ? QFileInfo(mapPath).dir().filePath(m_canary.zoneFile)
                                : numberedZoneNamesFile(mapPath);
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        m_zoneNamesLoaded = !QFileInfo::exists(path);
        if (m_zoneNamesLoaded) return true;
        setError(m_errorString + (m_errorString.isEmpty() ? QString() : QStringLiteral("\n"))
                 + QStringLiteral("Cannot read XML file: %1 (%2)").arg(path, f.errorString()));
        return false;
    }
    QXmlStreamReader xml(&f);
    QMap<int, QString> names;
    if (!xml.readNextStartElement() || xml.name() != QLatin1String("zones")) {
        setError(QStringLiteral("Cannot load %1: invalid root element").arg(path));
        return false;
    }
    while (xml.readNextStartElement()) {
        if (xml.name() == QLatin1String("zone")) {
            const QXmlStreamAttributes a = xml.attributes();
            int id = 0;
            if (requiredXmlInt(a, QLatin1String("zoneid"), id) && id > 0 && id <= 65535)
                names.insert(id, a.value(QLatin1String("name")).toString());
        }
        xml.skipCurrentElement();
    }
    while (!xml.atEnd()) xml.readNext();
    if (xml.hasError()) {
        setError(QStringLiteral("Cannot load %1: %2").arg(path, xml.errorString()));
        return false;
    }
    m_zoneNames = std::move(names);
    m_zoneNamesLoaded = true;
    return true;
}

bool OtbmReader::buildZonesXml(const QString &mapPath, QString &targetPath, QByteArray &data)
{
    targetPath.clear();
    data.clear();
    if (!m_zoneNamesLoaded) return true; // keep an unread file untouched
    QMap<int, QString> names = m_zoneNames;
    if (isCanaryFormat()) {
        for (const OtbmTile &tile : m_tiles)
            for (uint16_t id : tile.zone_ids.values())
                if (!names.contains(id)) names.insert(id, QStringLiteral("zone.%1").arg(id));
        if (m_canary.zoneFile.isEmpty() && names.isEmpty()) return true;
        if (m_canary.zoneFile.isEmpty())
            m_canary.zoneFile = QFileInfo(mapPath).completeBaseName() + QStringLiteral("-zones.xml");
        targetPath = QFileInfo(mapPath).dir().filePath(m_canary.zoneFile);
    } else {
        const QString path = numberedZoneNamesFile(mapPath);
        if (names.isEmpty() && !QFileInfo::exists(path)) return true;
        targetPath = path;
    }
    QBuffer buffer(&data);
    if (!buffer.open(QIODevice::WriteOnly)) {
        setError(QStringLiteral("Cannot prepare zone data"));
        return false;
    }
    QXmlStreamWriter xml(&buffer);
    xml.setAutoFormatting(true);
    xml.setAutoFormattingIndent(-1);
    xml.writeStartDocument();
    xml.writeStartElement(QStringLiteral("zones"));
    for (auto it = names.cbegin(); it != names.cend(); ++it) {
        xml.writeStartElement(QStringLiteral("zone"));
        xml.writeAttribute(QStringLiteral("name"), it.value());
        xml.writeAttribute(QStringLiteral("zoneid"), QString::number(it.key()));
        xml.writeEndElement();
    }
    xml.writeEndElement();
    xml.writeEndDocument();
    if (xml.hasError()) {
        setError(QStringLiteral("Failed to build zone XML: %1").arg(targetPath));
        return false;
    }
    return true;
}

OtbmHouse *OtbmReader::houseById(int id)
{
    for (OtbmHouse &h : m_houses)
        if (static_cast<int>(h.id) == id) return &h;
    return nullptr;
}

QVariantList OtbmReader::housesList() const
{
    QVariantList out;
    QHash<uint32_t, int> sizes;
    for (const OtbmTile &t : m_tiles)
        if (t.is_house && t.house_id > 0) sizes[t.house_id]++;
    for (const OtbmHouse &h : m_houses) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), h.id);
        m.insert(QStringLiteral("name"), h.name);
        m.insert(QStringLiteral("rent"), h.rent);
        m.insert(QStringLiteral("townId"), h.townId);
        m.insert(QStringLiteral("guildhall"), h.guildhall);
        m.insert(QStringLiteral("entryX"), h.entryX);
        m.insert(QStringLiteral("entryY"), h.entryY);
        m.insert(QStringLiteral("entryZ"), h.entryZ);
        m.insert(QStringLiteral("size"), sizes.value(h.id, 0));
        out.push_back(m);
    }
    return out;
}

int OtbmReader::addHouse(int townId)
{
    uint32_t maxId = 0;
    for (const OtbmHouse &h : m_houses) maxId = std::max(maxId, h.id);
    for (const OtbmTile &tile : m_tiles)
        if (tile.is_house) maxId = std::max(maxId, tile.house_id);
    if (maxId >= static_cast<uint32_t>(std::numeric_limits<int>::max())) return 0;
    OtbmHouse h;
    h.id = maxId + 1;
    h.name = QStringLiteral("Unnamed House #%1").arg(h.id);
    h.townId = townId;
    m_houses.push_back(std::move(h));
    m_housesModified = true;
    emit mapChanged();
    return static_cast<int>(maxId + 1);
}

void OtbmReader::setHouseTownId(int id, int townId)
{
    OtbmHouse *h = houseById(id);
    if (!h || h->townId == townId) return;
    h->townId = townId;
    m_housesModified = true;
    emit mapChanged();
}

void OtbmReader::removeHouse(int id)
{
    auto it = std::find_if(m_houses.begin(), m_houses.end(),
                           [id](const OtbmHouse &h) { return static_cast<int>(h.id) == id; });
    if (it == m_houses.end()) return;

    beginUndoGroup();
    removeHouseDefinition(static_cast<size_t>(it - m_houses.begin()));
    for (OtbmTile &t : m_tiles)
        if (t.is_house && static_cast<int>(t.house_id) == id)
            clearHouseTileAt(t.x, t.y, t.z);
    endUndoGroup();
}

void OtbmReader::setHouseName(int id, const QString &name)
{
    OtbmHouse *h = houseById(id);
    if (!h || h->name == name || name.isEmpty()) return;
    h->name = name;
    m_housesModified = true;
    emit mapChanged();
}

void OtbmReader::setHouseRent(int id, int rent)
{
    OtbmHouse *h = houseById(id);
    if (!h || h->rent == rent || rent < 0) return;
    h->rent = rent;
    m_housesModified = true;
    emit mapChanged();
}

void OtbmReader::setHouseEntry(int id, int x, int y, int z)
{
    OtbmHouse *h = houseById(id);
    if (!h) return;
    if (x < 0 || x > 65535 || y < 0 || y > 65535 || z < 0 || z > 15
        || (x == 0 && y == 0 && z == 0)) return;
    const OtbmTile *tile = tileAt(x, y, z);
    if (!tile || tile->is_house) return;
    if (h->entryX == x && h->entryY == y && h->entryZ == z) return;
    recordHouse(static_cast<uint32_t>(id));
    h->entryX = x; h->entryY = y; h->entryZ = z;
    m_housesModified = true;
    emit mapChanged();
}

bool OtbmReader::setHouseTileAt(int x, int y, int z, uint32_t houseId)
{
    if (houseId == 0) return clearHouseTileAt(x, y, z);
    OtbmTile *t = tileForSpawnEdit(x, y, z);
    if (!t) return false;
    if (t->is_house && t->house_id == houseId) return true;
    t->is_house = true;
    t->house_id = houseId;
    t->flags |= static_cast<uint32_t>(OtbmTileFlag::TileProtection);
    if (m_housesXmlLoaded) m_housesModified = true;
    if (!m_undoGrouping) emit mapChanged();
    return true;
}

bool OtbmReader::clearHouseTileAt(int x, int y, int z)
{
    auto it = m_posIndex.find(posKey3d(x, y, z));
    if (it == m_posIndex.end()) return false;
    OtbmTile &t = m_tiles[static_cast<size_t>(it.value())];
    if (!t.is_house) return false;
    recordTile(x, y, z);
    t.is_house = false;
    t.house_id = 0;
    t.flags &= ~static_cast<uint32_t>(OtbmTileFlag::TileProtection);
    if (m_housesXmlLoaded) m_housesModified = true;
    if (!m_undoGrouping) emit mapChanged();
    return true;
}

bool OtbmReader::setMonsterChoicesAt(int x,int y,int z,const QVector<OtbmSpawnAlternative> &choices)
{
    const auto *tile = tileAt(x,y,z);
    if (!isCanaryFormat() || !tile || tile->creature_is_npc || tile->creature_name.isEmpty()) return false;
    for (const auto &choice : choices)
        if (choice.name.isEmpty() || choice.spawnTime < 1 || choice.direction < 0 || choice.direction > 3) return false;
    recordTile(x,y,z);
    const auto key = posKey3d(x,y,z);
    if (choices.isEmpty()) m_canary.monsterChoices.remove(key);
    else m_canary.monsterChoices[key] = choices;
    m_spawnsModified = true;
    if (!m_undoGrouping) emit mapChanged();
    return true;
}

bool OtbmReader::setNpcSpawnAt(int x,int y,int z,int radius)
{
    if (!m_loaded || !isCanaryFormat() || !validPosition(x,y,z) || radius < 0 || radius > 65535) return false;
    const auto key = posKey3d(x,y,z);
    if (m_canary.npcSpawnRadius.value(key) == radius) return false;
    if (!tileForSpawnEdit(x,y,z)) return false;
    if (radius == 0) m_canary.npcSpawnRadius.remove(key);
    else m_canary.npcSpawnRadius[key] = radius;
    m_canary.npcModified = true;
    if (!m_undoGrouping) emit mapChanged();
    return true;
}

bool OtbmReader::inNpcSpawnArea(int x, int y, int z) const
{
    for (auto area = m_canary.npcSpawnRadius.cbegin(); area != m_canary.npcSpawnRadius.cend(); ++area) {
        const int centerX = int(area.key() & 0xFFFFFF);
        const int centerY = int((area.key() >> 24) & 0xFFFFFF);
        const int centerZ = int(area.key() >> 48);
        if (centerZ == z && std::abs(centerX - x) <= area.value() && std::abs(centerY - y) <= area.value())
            return true;
    }
    return false;
}

bool OtbmReader::setSpawnAt(int x, int y, int z, int radius)
{
    if (radius <= 0) return clearSpawnAt(x, y, z);
    if (radius > 65535) return false;
    OtbmTile *t = tileForSpawnEdit(x, y, z);
    if (!t) return false;
    if (t->spawn_radius == radius) return true;
    t->spawn_radius = radius;
    m_spawnsModified = true;
    if (!m_undoGrouping) emit mapChanged();
    return true;
}

bool OtbmReader::setCreatureAt(int x, int y, int z, const QString &name, int spawntime, bool isNpc, int direction)
{
    if (name.isEmpty()) return clearCreatureAt(x, y, z);
    OtbmTile *t = tileForSpawnEdit(x, y, z);
    if (!t) return false;
    const int effectiveSpawnTime = spawntime > 0 ? spawntime : 60;
    const uint8_t effectiveDirection = direction >= 0 && direction <= 3
        ? static_cast<uint8_t>(direction)
        : (t->creature_name == name ? t->creature_direction : 0);
    if (t->creature_name == name && t->creature_spawntime == effectiveSpawnTime
        && t->creature_is_npc == isNpc && t->creature_direction == effectiveDirection) return true;
    if (t->creature_name != name || t->creature_is_npc != isNpc)
        m_canary.monsterChoices.remove(posKey3d(x,y,z));
    t->creature_name = name;
    t->creature_spawntime = effectiveSpawnTime;
    t->creature_is_npc = isNpc;
    t->creature_direction = effectiveDirection;
    m_spawnsModified = true;
    if (!m_undoGrouping) emit mapChanged();
    return true;
}

bool OtbmReader::clearSpawnAt(int x, int y, int z)
{
    auto it = m_posIndex.find(posKey3d(x, y, z));
    if (it == m_posIndex.end()) return false;
    OtbmTile &t = m_tiles[static_cast<size_t>(it.value())];
    if (t.spawn_radius == 0) return false;
    recordTile(x, y, z);
    t.spawn_radius = 0;
    m_spawnsModified = true;
    if (!m_undoGrouping) emit mapChanged();
    return true;
}

bool OtbmReader::clearCreatureAt(int x, int y, int z)
{
    auto it = m_posIndex.find(posKey3d(x, y, z));
    if (it == m_posIndex.end()) return false;
    OtbmTile &t = m_tiles[static_cast<size_t>(it.value())];
    if (t.creature_name.isEmpty()) return false;
    recordTile(x, y, z);
    m_canary.monsterChoices.remove(posKey3d(x,y,z));
    t.creature_name.clear();
    t.creature_direction = 0;
    m_spawnsModified = true;
    if (!m_undoGrouping) emit mapChanged();
    return true;
}

bool OtbmReader::setTopItemCount(int x, int y, int z, uint16_t count)
{
    auto it = m_posIndex.find(posKey3d(x, y, z));
    if (it == m_posIndex.end()) {
        return false;
    }
    OtbmTile &tile = m_tiles[static_cast<size_t>(it.value())];
    if (tile.items.empty()) {
        return false;
    }
    OtbmMapItem &top = tile.items.back();
    if (top.count == count) {
        return false;
    }
    recordTile(x, y, z);
    top.count = count;
    if (!m_undoGrouping) emit mapChanged();
    return true;
}

template <typename Mut>
bool OtbmReader::mutateTopItem(int x, int y, int z, Mut mut)
{
    auto it = m_posIndex.find(posKey3d(x, y, z));
    if (it == m_posIndex.end()) return false;
    OtbmTile &tile = m_tiles[static_cast<size_t>(it.value())];
    if (tile.items.empty()) return false;

    OtbmMapItem probe = tile.items.back();
    if (!mut(probe)) return false;

    recordTile(x, y, z);
    mut(tile.items.back());
    if (!m_undoGrouping) emit mapChanged();
    return true;
}

template <typename Mut>
bool OtbmReader::mutateItemAt(int x, int y, int z, int index, Mut mut)
{
    auto it = m_posIndex.find(posKey3d(x, y, z));
    if (it == m_posIndex.end()) return false;
    OtbmTile &tile = m_tiles[static_cast<size_t>(it.value())];
    if (index < 0 || index >= static_cast<int>(tile.items.size())) return false;

    OtbmMapItem probe = tile.items[static_cast<size_t>(index)];
    if (!mut(probe)) return false;

    recordTile(x, y, z);
    mut(tile.items[static_cast<size_t>(index)]);
    if (!m_undoGrouping) emit mapChanged();
    return true;
}

OtbmMapItem *OtbmReader::itemAtPath(OtbmTile &tile, const std::vector<int> &path)
{
    if (path.empty() || path[0] < 0
        || path[0] >= static_cast<int>(tile.items.size())) return nullptr;

    OtbmMapItem *item = &tile.items[static_cast<size_t>(path[0])];
    for (size_t depth = 1; depth < path.size(); ++depth) {
        if (!item->children() || path[depth] < 0
            || path[depth] >= static_cast<int>(item->children()->size())) return nullptr;
        item = &(*item->children())[static_cast<size_t>(path[depth])];
    }
    return item;
}

const OtbmMapItem *OtbmReader::itemAtPath(int x, int y, int z,
                                          const std::vector<int> &path) const
{
    auto it = m_posIndex.find(posKey3d(x, y, z));
    if (it == m_posIndex.end()) return nullptr;
    const OtbmTile &tile = m_tiles[static_cast<size_t>(it.value())];
    if (path.empty() || path[0] < 0
        || path[0] >= static_cast<int>(tile.items.size())) return nullptr;

    const OtbmMapItem *item = &tile.items[static_cast<size_t>(path[0])];
    for (size_t depth = 1; depth < path.size(); ++depth) {
        if (!item->children() || path[depth] < 0
            || path[depth] >= static_cast<int>(item->children()->size())) return nullptr;
        item = &(*item->children())[static_cast<size_t>(path[depth])];
    }
    return item;
}

bool OtbmReader::setItemCountAt(int x, int y, int z, int index, uint16_t count)
{
    return mutateItemAt(x, y, z, index, [count](OtbmMapItem &item) {
        if (item.count == count && item.has_subtype_attribute) return false;
        item.count = count;
        item.has_subtype_attribute = true;
        return true;
    });
}

bool OtbmReader::setItemChargesAt(int x, int y, int z, int index, uint16_t charges)
{
    return mutateItemAt(x, y, z, index, [charges](OtbmMapItem &item) {
        if (item.count == charges && item.has_subtype_attribute) return false;
        if (!item.has_subtype_attribute || charges > 255)
            item.subtype_attribute = static_cast<uint8_t>(OtbmAttribute::Charges);
        item.count = charges;
        item.has_subtype_attribute = true;
        return true;
    });
}

bool OtbmReader::setItemServerIdAt(int x, int y, int z, int index,
                                   uint16_t serverId)
{
    if (serverId == 0) return false;
    return mutateItemAt(x, y, z, index, [serverId](OtbmMapItem &item) {
        if (item.server_id == serverId) return false;
        item.server_id = serverId;
        return true;
    });
}

bool OtbmReader::setItemActionIdAt(int x, int y, int z, int index, uint16_t actionId)
{
    return mutateItemAt(x, y, z, index, [actionId](OtbmMapItem &item) {
        if (item.actionId() == actionId) return false;
        item.setActionId(actionId);
        return true;
    });
}

bool OtbmReader::setItemUniqueIdAt(int x, int y, int z, int index, uint16_t uniqueId)
{
    return mutateItemAt(x, y, z, index, [uniqueId](OtbmMapItem &item) {
        if (item.uniqueId() == uniqueId) return false;
        item.setUniqueId(uniqueId);
        return true;
    });
}

bool OtbmReader::setItemTextAt(int x, int y, int z, int index, const QString &text)
{
    return mutateItemAt(x, y, z, index, [&text](OtbmMapItem &item) {
        const QString current = item.extra ? item.extra->text : QString();
        if (current == text || (text.isEmpty() && !item.extra)) return false;
        item.ensureExtra().text = text;
        return true;
    });
}

bool OtbmReader::setItemDescriptionAt(int x, int y, int z, int index,
                                      const QString &description)
{
    return mutateItemAt(x, y, z, index, [&description](OtbmMapItem &item) {
        const QString current = item.extra ? item.extra->description : QString();
        if (current == description || (description.isEmpty() && !item.extra)) return false;
        item.ensureExtra().description = description;
        return true;
    });
}

bool OtbmReader::setItemDepotIdAt(int x, int y, int z, int index, uint16_t depotId)
{
    return mutateItemAt(x, y, z, index, [depotId](OtbmMapItem &item) {
        if (item.depotId() == depotId) return false;
        item.setDepotId(depotId);
        return true;
    });
}

bool OtbmReader::setItemDoorIdAt(int x, int y, int z, int index, uint8_t doorId)
{
    return mutateItemAt(x, y, z, index, [doorId](OtbmMapItem &item) {
        const uint8_t current = item.extra ? item.extra->door_id : 0;
        if (current == doorId || (doorId == 0 && !item.extra)) return false;
        item.ensureExtra().door_id = doorId;
        return true;
    });
}

bool OtbmReader::setItemTierAt(int x, int y, int z, int index, uint8_t tier)
{
    return mutateItemAt(x, y, z, index, [tier](OtbmMapItem &item) {
        const uint32_t current = item.extra ? item.extra->tier : 0;
        if (current == tier || (tier == 0 && !item.extra)) return false;
        item.ensureExtra().tier = tier;
        return true;
    });
}

bool OtbmReader::setItemAttributeMapAt(int x, int y, int z, int index,
                                       const QVariantList &attributes)
{
    if (m_otbmVersion < static_cast<uint32_t>(OtbmVersion::V4)) return false;

    const OtbmMapItem *originalItem = itemAtPath(x, y, z, {index});
    if (!originalItem) return false;
    std::vector<OtbmItemExtra::NamedAttribute> encoded;
    encoded.reserve(static_cast<size_t>(attributes.size()));
    QSet<QByteArray> keys;
    for (const QVariant &value : attributes) {
        const QVariantMap map = value.toMap();
        const QString keyText = map.value(QStringLiteral("key")).toString();
        QByteArray key = QByteArray::fromBase64(map.value(QStringLiteral("keyRawBase64")).toByteArray());
        if (key.isEmpty() || decodeMapText(key) != keyText) key = keyText.toUtf8();
        if (!map.contains(QStringLiteral("keyRawBase64")) && originalItem->extra) {
            for (const auto &attribute : originalItem->extra->attribute_map)
                if (decodeMapText(attribute.key) == keyText) { key = attribute.key; break; }
        }
        if (key.isEmpty() || key.size() > 65535 || keys.contains(key)) {
            setError(QStringLiteral("Invalid custom attribute name or duplicate key: %1").arg(keyText));
            return false;
        }
        keys.insert(key);

        const QString typeName =
            map.value(QStringLiteral("type")).toString().toLower();
        const QString text = map.value(QStringLiteral("value")).toString();
        uint8_t type = 0;
        QByteArray raw;
        if (typeName == QLatin1String("string")) {
            type = 1;
            const QByteArray originalRaw = QByteArray::fromBase64(map.value(QStringLiteral("rawBase64")).toByteArray());
            const bool unchanged = originalRaw.size() >= 4
                && rawU32(originalRaw) == static_cast<uint32_t>(originalRaw.size() - 4)
                && decodeMapText(QByteArrayView(originalRaw).sliced(4)) == text;
            raw = unchanged ? originalRaw : stringAttributeValue(text);
        } else if (typeName == QLatin1String("number")) {
            bool ok = false;
            const qint32 number = text.toInt(&ok);
            if (!ok) {
                setError(QStringLiteral("Invalid custom attribute value: %1").arg(keyText));
                return false;
            }
            type = 2;
            raw = integerAttributeValue(number);
        } else if (typeName == QLatin1String("float")) {
            bool ok = false;
            const float number = text.toFloat(&ok);
            if (!ok) {
                setError(QStringLiteral("Invalid custom attribute value: %1").arg(keyText));
                return false;
            }
            type = 3;
            uint32_t bits = 0;
            std::memcpy(&bits, &number, sizeof(bits));
            appendU32(raw, bits);
        } else if (typeName == QLatin1String("boolean")) {
            type = 4;
            const bool enabled = text == QLatin1String("1")
                                 || text.compare(QLatin1String("true"),
                                                 Qt::CaseInsensitive) == 0;
            raw.append(static_cast<char>(enabled ? 1 : 0));
        } else if (typeName == QLatin1String("double")) {
            bool ok = false;
            const double number = text.toDouble(&ok);
            if (!ok) {
                setError(QStringLiteral("Invalid custom attribute value: %1").arg(keyText));
                return false;
            }
            type = 5;
            quint64 bits = 0;
            std::memcpy(&bits, &number, sizeof(bits));
            for (int byte = 0; byte < 8; ++byte)
                raw.append(static_cast<char>((bits >> (byte * 8)) & 0xFF));
        } else {
            type = static_cast<uint8_t>(
                std::clamp(map.value(QStringLiteral("typeId")).toInt(), 0, 255));
            raw = QByteArray::fromBase64(
                map.value(QStringLiteral("rawBase64")).toByteArray());
        }
        encoded.push_back({key, type, raw});
    }

    return mutateItemAt(x, y, z, index,
                        [&encoded](OtbmMapItem &item) {
        OtbmItemExtra &extra = item.ensureExtra();
        if (extra.has_attribute_map && extra.attribute_map == encoded)
            return false;
        extra.has_attribute_map = true;
        extra.attribute_map = encoded;
        return true;
    });
}

bool OtbmReader::setItemTeleportAt(int x, int y, int z, int index,
                                   int destX, int destY, int destZ)
{
    const bool clear = destX < 0 || destY < 0 || destZ < 0 || destZ > 15;
    return mutateItemAt(x, y, z, index,
                        [clear, destX, destY, destZ](OtbmMapItem &item) {
        const bool had = item.extra && item.extra->has_teleport;
        if (clear) {
            if (!had) return false;
            item.extra->has_teleport = false;
            item.extra->tele_x = item.extra->tele_y = 0;
            item.extra->tele_z = 0;
            return true;
        }
        if (destX > 65535 || destY > 65535) return false;
        if (had && item.extra->tele_x == destX && item.extra->tele_y == destY
            && item.extra->tele_z == destZ) return false;
        OtbmItemExtra &extra = item.ensureExtra();
        extra.has_teleport = true;
        extra.tele_x = static_cast<uint16_t>(destX);
        extra.tele_y = static_cast<uint16_t>(destY);
        extra.tele_z = static_cast<uint8_t>(destZ);
        return true;
    });
}

bool OtbmReader::addContainerChild(int x, int y, int z,
                                   const std::vector<int> &path, uint16_t serverId)
{
    auto tileIt = m_posIndex.find(posKey3d(x, y, z));
    if (tileIt == m_posIndex.end() || serverId == 0) return false;
    OtbmTile &tile = m_tiles[static_cast<size_t>(tileIt.value())];
    if (!itemAtPath(tile, path)) return false;

    recordTile(x, y, z);
    OtbmMapItem *container = itemAtPath(tile, path);
    OtbmMapItem child = makeItem(serverId);
    container->ensureChildren().push_back(std::move(child));
    ++m_itemCount;
    if (!m_undoGrouping) emit mapChanged();
    return true;
}

bool OtbmReader::removeContainerChild(int x, int y, int z,
                                      const std::vector<int> &path, int childIndex)
{
    auto tileIt = m_posIndex.find(posKey3d(x, y, z));
    if (tileIt == m_posIndex.end()) return false;
    OtbmTile &tile = m_tiles[static_cast<size_t>(tileIt.value())];
    OtbmMapItem *container = itemAtPath(tile, path);
    if (!container || !container->children() || childIndex < 0
        || childIndex >= static_cast<int>(container->children()->size())) return false;

    recordTile(x, y, z);
    container = itemAtPath(tile, path);
    auto child = container->children()->begin() + childIndex;
    m_itemCount -= countItems(*child);
    container->children()->erase(child);
    if (!m_undoGrouping) emit mapChanged();
    return true;
}

bool OtbmReader::moveContainerChild(int x, int y, int z,
                                    const std::vector<int> &path,
                                    int childIndex, int delta)
{
    auto tileIt = m_posIndex.find(posKey3d(x, y, z));
    if (tileIt == m_posIndex.end() || delta == 0) return false;
    OtbmTile &tile = m_tiles[static_cast<size_t>(tileIt.value())];
    OtbmMapItem *container = itemAtPath(tile, path);
    const int target = childIndex + delta;
    if (!container || !container->children() || childIndex < 0 || target < 0
        || childIndex >= static_cast<int>(container->children()->size())
        || target >= static_cast<int>(container->children()->size())) return false;

    recordTile(x, y, z);
    container = itemAtPath(tile, path);
    std::swap((*container->children())[static_cast<size_t>(childIndex)],
              (*container->children())[static_cast<size_t>(target)]);
    if (!m_undoGrouping) emit mapChanged();
    return true;
}

bool OtbmReader::setTopItemActionId(int x, int y, int z, uint16_t actionId)
{
    return mutateTopItem(x, y, z, [actionId](OtbmMapItem &i) {
        if (i.actionId() == actionId) return false;
        i.setActionId(actionId);
        return true;
    });
}

bool OtbmReader::setTopItemUniqueId(int x, int y, int z, uint16_t uniqueId)
{
    return mutateTopItem(x, y, z, [uniqueId](OtbmMapItem &i) {
        if (i.uniqueId() == uniqueId) return false;
        i.setUniqueId(uniqueId);
        return true;
    });
}

bool OtbmReader::setTopItemText(int x, int y, int z, const QString &text)
{
    return mutateTopItem(x, y, z, [&text](OtbmMapItem &i) {
        const QString cur = i.extra ? i.extra->text : QString();
        if (cur == text) return false;

        if (text.isEmpty() && !i.extra) return false;
        i.ensureExtra().text = text;
        return true;
    });
}

bool OtbmReader::setTopItemTeleport(int x, int y, int z, int destX, int destY, int destZ)
{
    const bool clear = destX < 0 || destY < 0 || destZ < 0 || destZ > 15;
    return mutateTopItem(x, y, z, [clear, destX, destY, destZ](OtbmMapItem &i) {
        const bool had = i.extra && i.extra->has_teleport;
        if (clear) {
            if (!had) return false;
            i.extra->has_teleport = false;
            i.extra->tele_x = i.extra->tele_y = 0;
            i.extra->tele_z = 0;
            return true;
        }
        if (had && i.extra->tele_x == destX && i.extra->tele_y == destY
            && i.extra->tele_z == destZ) return false;
        OtbmItemExtra &e = i.ensureExtra();
        e.has_teleport = true;
        e.tele_x = static_cast<uint16_t>(destX);
        e.tele_y = static_cast<uint16_t>(destY);
        e.tele_z = static_cast<uint8_t>(destZ);
        return true;
    });
}

int OtbmReader::countItemsOnTile(int x, int y, int z, int serverId) const
{
    if (serverId <= 0) return 0;
    const OtbmTile *t = tileAt(x, y, z);
    return t ? countMatches(t->items, static_cast<uint16_t>(serverId)) : 0;
}

int OtbmReader::countItemsOnMap(int serverId) const
{
    if (serverId <= 0) return 0;
    const uint16_t sid = static_cast<uint16_t>(serverId);
    int n = 0;
    for (const OtbmTile &t : m_tiles) n += countMatches(t.items, sid);
    return n;
}

QVariantMap OtbmReader::findFirstItemOnMap(int serverId) const
{
    QVariantMap out;
    if (serverId <= 0) return out;
    const uint16_t sid = static_cast<uint16_t>(serverId);
    for (const OtbmTile &t : m_tiles) {
        if (!hasMatch(t.items, sid)) continue;
        out.insert(QStringLiteral("x"), t.x);
        out.insert(QStringLiteral("y"), t.y);
        out.insert(QStringLiteral("z"), t.z);
        return out;
    }
    return out;
}

int OtbmReader::replaceItemsOnMap(const QHash<uint16_t, uint16_t> &replacements)
{
    if (replacements.isEmpty()) return 0;
    int n = 0;
    m_lastAffected.clear();
    beginUndoGroup();
    for (OtbmTile &t : m_tiles) {
        if (!hasAnyMatch(t.items, replacements)) continue;
        recordTile(t.x, t.y, t.z);
        n += replaceMatchesByMap(t.items, replacements);
        m_lastAffected.push_back({ t.x, t.y, t.z });
    }
    endUndoGroup();
    if (n > 0) emit mapChanged();
    return n;
}

int OtbmReader::removeItemsOnMap(uint16_t serverId)
{
    if (serverId == 0) return 0;
    int n = 0;
    m_lastAffected.clear();
    const std::vector<uint16_t> ids{ serverId };
    beginUndoGroup();
    for (OtbmTile &t : m_tiles) {
        if (!hasMatch(t.items, serverId)) continue;
        recordTile(t.x, t.y, t.z);
        int removedNodes = 0;
        n += removeMatches(t.items, ids, removedNodes);
        m_itemCount -= removedNodes;
        m_lastAffected.push_back({ t.x, t.y, t.z });
    }
    endUndoGroup();
    if (n > 0) emit mapChanged();
    return n;
}

uint32_t OtbmReader::tileFlags(int x, int y, int z) const
{
    auto it = m_posIndex.find(posKey3d(x, y, z));
    if (it == m_posIndex.end()) return 0;
    return m_tiles[static_cast<size_t>(it.value())].flags;
}

void OtbmReader::setNumberedZonesEnabled(bool enabled)
{
    if (!m_loaded || m_numberedZonesEnabled == enabled) return;
    m_numberedZonesEnabled = enabled;
    m_dirty=true;emit dirtyChanged();
    emit mapChanged();
}

QString OtbmReader::zoneName(int id) const
{
    const QString name = m_zoneNames.value(id);
    if (isCanaryFormat() && name == QStringLiteral("zone.%1").arg(id)) return {};
    return name;
}

bool OtbmReader::setZoneName(int id, const QString &name)
{
    if (!canNameZones() || id < 1 || id > 65535) return false;
    const QString trimmed = name.trimmed();
    if (zoneName(id) == trimmed) return true;
    if (trimmed.isEmpty())
        m_zoneNames.remove(id);
    else
        m_zoneNames.insert(id, trimmed);
    setDirty(true);
    emit zoneNamesChanged();
    return true;
}

QString OtbmReader::zoneDisplayName(int id) const
{
    const QString name = zoneName(id);
    return name.isEmpty() ? QStringLiteral("Zone %1").arg(id)
                          : name + QStringLiteral(" (#%1)").arg(id);
}

bool OtbmReader::setTileZoneIds(int x, int y, int z, const TileZoneIds &ids)
{
    if (!m_loaded || x < 0 || x > 65535 || y < 0 || y > 65535 || z < 0 || z > 15) return false;
    auto *tile = tileAt(x, y, z);
    if (tile ? tile->zone_ids.values() == ids.values() : ids.empty()) return false;
    recordTile(x, y, z);
    const TileZoneIds previous=tile?tile->zone_ids:TileZoneIds{};
    getOrCreateTileRaw(x, y, z)->zone_ids = ids;
    updateZoneIndex(x,y,z,previous,ids);
    if (!m_undoGrouping) emit mapChanged();
    return true;
}

bool OtbmReader::editNumberedZone(int x,int y,int z,int id,bool erase)
{
    if(!m_numberedZonesEnabled || id<0 || id>65535)return false;
    const auto *tile=tileAt(x,y,z);TileZoneIds ids=tile?tile->zone_ids:TileZoneIds{};
    if(!id)ids.clear();else if(erase)ids.remove(uint16_t(id));else ids.add(uint16_t(id));
    return setTileZoneIds(x,y,z,ids);
}
bool OtbmReader::setTileFlags(int x, int y, int z, uint32_t flags)
{
    auto it = m_posIndex.find(posKey3d(x, y, z));
    if (it == m_posIndex.end()) {
        return false;
    }
    OtbmTile &tile = m_tiles[static_cast<size_t>(it.value())];
    flags &= ~0x40u;
    if (tile.flags == flags) {
        return false;
    }
    recordTile(x, y, z);
    tile.flags = flags;
    if (!m_undoGrouping) emit mapChanged();
    return true;
}

bool OtbmReader::removeTopItem(int x, int y, int z)
{
    auto it = m_posIndex.find(posKey3d(x, y, z));
    if (it == m_posIndex.end()) {
        return false;
    }
    OtbmTile &tile = m_tiles[static_cast<size_t>(it.value())];
    if (tile.items.empty()) {
        return false;
    }
    recordTile(x, y, z);
    m_itemCount -= countItems(tile.items.back());
    tile.items.pop_back();
    if (!m_undoGrouping) emit mapChanged();
    return true;
}

bool OtbmReader::removeItemAt(int x, int y, int z, int index)
{
    auto it = m_posIndex.find(posKey3d(x, y, z));
    if (it == m_posIndex.end()) {
        return false;
    }

    OtbmTile &tile = m_tiles[static_cast<size_t>(it.value())];
    if (index < 0 || index >= static_cast<int>(tile.items.size())) {
        return false;
    }

    recordTile(x, y, z);
    auto item = tile.items.begin() + index;
    m_itemCount -= countItems(*item);
    tile.items.erase(item);
    if (!m_undoGrouping) emit mapChanged();
    return true;
}

bool OtbmReader::moveItemAt(int x, int y, int z, int index, int targetIndex)
{
    auto it = m_posIndex.find(posKey3d(x, y, z));
    if (it == m_posIndex.end()) return false;

    OtbmTile &tile = m_tiles[static_cast<size_t>(it.value())];
    const int size = static_cast<int>(tile.items.size());
    if (index < 0 || index >= size || targetIndex < 0 || targetIndex >= size
        || index == targetIndex) {
        return false;
    }

    recordTile(x, y, z);
    if (index < targetIndex) {
        std::rotate(tile.items.begin() + index,
                    tile.items.begin() + index + 1,
                    tile.items.begin() + targetIndex + 1);
    } else {
        std::rotate(tile.items.begin() + targetIndex,
                    tile.items.begin() + index,
                    tile.items.begin() + index + 1);
    }
    if (!m_undoGrouping) emit mapChanged();
    return true;
}

int OtbmReader::removeItemsById(int x, int y, int z, const std::vector<uint16_t> &ids, bool deep)
{
    if (ids.empty()) return 0;
    auto it = m_posIndex.find(posKey3d(x, y, z));
    if (it == m_posIndex.end()) return 0;
    OtbmTile &tile = m_tiles[static_cast<size_t>(it.value())];

    bool any = false;
    if (deep) {
        for (uint16_t id : ids) if (hasMatch(tile.items, id)) { any = true; break; }
    } else {
        for (const OtbmMapItem &item : tile.items)
            if (std::find(ids.begin(), ids.end(), item.server_id) != ids.end()) { any = true; break; }
    }
    if (!any) return 0;

    recordTile(x, y, z);
    int removed = 0;
    if (deep) {
        int removedNodes = 0;
        removed = removeMatches(tile.items, ids, removedNodes);
        m_itemCount -= removedNodes;
    } else {

        for (auto vit = tile.items.begin(); vit != tile.items.end(); ) {
            if (std::find(ids.begin(), ids.end(), vit->server_id) != ids.end()) {
                m_itemCount -= countItems(*vit);
                vit = tile.items.erase(vit);
                ++removed;
            } else {
                ++vit;
            }
        }
    }
    if (removed > 0 && !m_undoGrouping) emit mapChanged();
    return removed;
}

void OtbmReader::recordTile(int x, int y, int z)
{
    const quint64 key = posKey3d(x, y, z);

    if (m_undoGrouping && m_groupRecorded.contains(key)) return;

    TileSnapshot snap;
    snap.x = x; snap.y = y; snap.z = z;
    auto it = m_posIndex.find(key);
    if (it != m_posIndex.end()) {
        snap.existed = true;
        const OtbmTile &t = m_tiles[static_cast<size_t>(it.value())];
        snap.items.assign(t.items.begin(), t.items.end());
        snap.flags = t.flags;
        snap.zone_ids = t.zone_ids;
        snap.spawn_radius = t.spawn_radius;
        snap.monsterChoices = m_canary.monsterChoices.value(posKey3d(t.x,t.y,t.z));
        snap.npcRadius = m_canary.npcSpawnRadius.value(posKey3d(t.x,t.y,t.z));
        snap.creature_name = t.creature_name;
        snap.creature_spawntime = t.creature_spawntime;
        snap.creature_is_npc = t.creature_is_npc;
        snap.creature_direction = t.creature_direction;
        snap.is_house = t.is_house;
        snap.house_id = t.house_id;
    }

    if (m_undoGrouping) {
        m_groupRecorded.insert(key);
        m_currentGroup.tiles.push_back(std::move(snap));
    } else {
        UndoAction a;
        a.tiles.push_back(std::move(snap));
        pushUndo(std::move(a));
    }
}

void OtbmReader::pushUndo(UndoAction &&action)
{
    m_redoStack.clear();
    m_redoBytes = 0;
    if (action.isEmpty()) return;
    ++m_editOperationCount;
    m_changedTileCount += static_cast<qint64>(action.tiles.size());
    emit activityOperation(QStringLiteral("edit"), static_cast<qint64>(action.tiles.size()));
    if (m_undoLimit <= 0) return;
    action.bytes = estimateActionBytes(action);
    m_undoBytes += action.bytes;
    m_undoStack.push_back(std::move(action));
    trimUndoHistory();
    trimHistoryMemory();
}

qsizetype OtbmReader::estimateItemDynamicBytes(const OtbmMapItem &item)
{
    qsizetype bytes = 0;
    if (item.extra) {
        const OtbmItemExtra &extra = *item.extra;
        bytes += static_cast<qsizetype>(sizeof(OtbmItemExtra));
        bytes += extra.text.capacity() * static_cast<qsizetype>(sizeof(QChar));
        bytes += extra.description.capacity() * static_cast<qsizetype>(sizeof(QChar));
        bytes += extra.podium_raw.capacity() + extra.text_original.capacity()
                 + extra.description_original.capacity();
        bytes += static_cast<qsizetype>(extra.attribute_map.capacity())
                 * static_cast<qsizetype>(sizeof(OtbmItemExtra::NamedAttribute));
        for (const OtbmItemExtra::NamedAttribute &attribute : extra.attribute_map) {
            bytes += attribute.key.capacity();
            bytes += attribute.value_raw.capacity();
        }
    }
    if (item.children()) {
        bytes += static_cast<qsizetype>(sizeof(std::vector<OtbmMapItem>));
        bytes += static_cast<qsizetype>(item.children()->capacity())
                 * static_cast<qsizetype>(sizeof(OtbmMapItem));
        for (const OtbmMapItem &child : *item.children())
            bytes += estimateItemDynamicBytes(child);
    }
    return bytes;
}

qsizetype OtbmReader::estimateActionBytes(const UndoAction &action)
{
    qsizetype bytes = static_cast<qsizetype>(sizeof(UndoAction));
    bytes += static_cast<qsizetype>(action.houses.capacity())
             * static_cast<qsizetype>(sizeof(UndoAction::HouseSnapshot));
    const auto definitionBytes = [](const auto &definitions) {
        return static_cast<qsizetype>(definitions.capacity() * sizeof(definitions.front()));
    };
    bytes += definitionBytes(action.townDefinitions) + definitionBytes(action.houseDefinitions)
        + definitionBytes(action.waypointDefinitions);
    bytes += static_cast<qsizetype>(action.tiles.capacity())
             * static_cast<qsizetype>(sizeof(TileSnapshot));
    for (const TileSnapshot &snapshot : action.tiles) {
        bytes += snapshot.monsterChoices.capacity() * sizeof(OtbmSpawnAlternative);
        for (const auto &choice : snapshot.monsterChoices) bytes += choice.name.capacity() * sizeof(QChar);
        bytes += snapshot.zone_ids.values().capacity() * sizeof(uint16_t);
        bytes += snapshot.creature_name.capacity()
                 * static_cast<qsizetype>(sizeof(QChar));
        bytes += static_cast<qsizetype>(snapshot.items.capacity())
                 * static_cast<qsizetype>(sizeof(OtbmMapItem));
        for (const OtbmMapItem &item : snapshot.items)
            bytes += estimateItemDynamicBytes(item);
    }
    return bytes;
}

void OtbmReader::trimUndoHistory()
{
    while (static_cast<int>(m_undoStack.size()) > m_undoLimit) {
        m_undoBytes -= m_undoStack.front().bytes;
        m_undoStack.pop_front();
    }
}

void OtbmReader::trimRedoHistory()
{
    while (static_cast<int>(m_redoStack.size()) > m_undoLimit) {
        m_redoBytes -= m_redoStack.front().bytes;
        m_redoStack.pop_front();
    }
}

void OtbmReader::trimHistoryMemory()
{
    while (m_undoBytes + m_redoBytes > kHistoryByteLimit
           && m_undoStack.size() + m_redoStack.size() > 1) {
        if (m_undoStack.size() > 1 || m_redoStack.empty()) {
            m_undoBytes -= m_undoStack.front().bytes;
            m_undoStack.pop_front();
        } else {
            m_redoBytes -= m_redoStack.front().bytes;
            m_redoStack.pop_front();
        }
    }
}

OtbmReader::TileSnapshot OtbmReader::currentSnapshot(int x, int y, int z) const
{
    TileSnapshot snap;
    snap.x = x; snap.y = y; snap.z = z;
    auto it = m_posIndex.find(posKey3d(x, y, z));
    if (it != m_posIndex.end()) {
        snap.existed = true;
        const OtbmTile &t = m_tiles[static_cast<size_t>(it.value())];
        snap.items.assign(t.items.begin(), t.items.end());
        snap.flags = t.flags;
        snap.zone_ids = t.zone_ids;
        snap.spawn_radius = t.spawn_radius;
        snap.monsterChoices = m_canary.monsterChoices.value(posKey3d(t.x,t.y,t.z));
        snap.npcRadius = m_canary.npcSpawnRadius.value(posKey3d(t.x,t.y,t.z));
        snap.creature_name = t.creature_name;
        snap.creature_spawntime = t.creature_spawntime;
        snap.creature_is_npc = t.creature_is_npc;
        snap.creature_direction = t.creature_direction;
        snap.is_house = t.is_house;
        snap.house_id = t.house_id;
    }
    return snap;
}

void OtbmReader::beginUndoGroup()
{
    m_groupWasDirty=m_dirty;
    m_undoGrouping = true;
    m_currentGroup = UndoAction{};
    m_groupRecorded.clear();
}

void OtbmReader::endUndoGroup()
{
    m_undoGrouping = false;
    m_groupRecorded.clear();
    const bool pushed = !m_currentGroup.isEmpty();
    if (pushed) {
        pushUndo(std::move(m_currentGroup));
    }
    m_currentGroup = UndoAction{};
    if (pushed) emit mapChanged();
}

void OtbmReader::cancelUndoGroup()
{
    if(!m_undoGrouping)return;
    m_undoGrouping=false;
    restoreSnapshots(m_currentGroup.tiles);
    UndoAction discarded;
    restoreDefinitions(m_currentGroup, discarded);
    restoreHouseSnapshots(m_currentGroup.houses);
    m_currentGroup=UndoAction{};m_groupRecorded.clear();invalidateZoneIndex();
    emit mapChanged();setDirty(m_groupWasDirty);
}

void OtbmReader::setUndoLimit(int n)
{
    m_undoLimit = n < 0 ? 0 : n;
    trimUndoHistory();
    trimRedoHistory();
    trimHistoryMemory();
}

void OtbmReader::restoreSnapshots(const std::vector<TileSnapshot> &snapshots)
{
    m_lastUndoStructural = false;
    std::vector<int> removals;
    removals.reserve(snapshots.size());

    auto applyToTile = [this](OtbmTile &tile, const TileSnapshot &snap) {
        if (tile.spawn_radius != snap.spawn_radius
            || tile.creature_name != snap.creature_name
            || tile.creature_spawntime != snap.creature_spawntime
            || tile.creature_is_npc != snap.creature_is_npc
            || tile.creature_direction != snap.creature_direction) {
            m_spawnsModified = true;
        }
        if (m_housesXmlLoaded
            && (tile.is_house != snap.is_house || tile.house_id != snap.house_id)) {
            m_housesModified = true;
        }
        for (const OtbmMapItem &item : tile.items) m_itemCount -= countItems(item);
        tile.items = snap.items;
        tile.flags = snap.flags;
        applyZoneIndexChange(snap.x, snap.y, snap.z, tile.zone_ids, snap.zone_ids);
        tile.zone_ids = snap.zone_ids;
        tile.spawn_radius = snap.spawn_radius;
        const auto spawnKey = posKey3d(snap.x,snap.y,snap.z);
        if (snap.monsterChoices.isEmpty()) m_canary.monsterChoices.remove(spawnKey);
        else m_canary.monsterChoices[spawnKey] = snap.monsterChoices;
        if (snap.npcRadius <= 0) m_canary.npcSpawnRadius.remove(spawnKey);
        else m_canary.npcSpawnRadius[spawnKey] = snap.npcRadius;
        tile.creature_name = snap.creature_name;
        tile.creature_spawntime = snap.creature_spawntime;
        tile.creature_is_npc = snap.creature_is_npc;
        tile.creature_direction = snap.creature_direction;
        tile.is_house = snap.is_house;
        tile.house_id = snap.house_id;
        for (const OtbmMapItem &item : tile.items) m_itemCount += countItems(item);
    };

    for (const TileSnapshot &snap : snapshots) {
        const quint64 key = posKey3d(snap.x, snap.y, snap.z);
        if (!snap.existed) {
            m_canary.monsterChoices.remove(key);
            m_canary.npcSpawnRadius.remove(key);
        }
        const auto current = m_posIndex.constFind(key);
        if (current != m_posIndex.cend()) {
            const int index = current.value();
            if (snap.existed) {
                applyToTile(m_tiles[static_cast<size_t>(index)], snap);
            } else {
                const OtbmTile &tile = m_tiles[static_cast<size_t>(index)];
                for (const OtbmMapItem &item : tile.items)
                    m_itemCount -= countItems(item);
                if (tile.spawn_radius > 0 || !tile.creature_name.isEmpty())
                    m_spawnsModified = true;
                if (tile.is_house) m_housesModified = true;
                applyZoneIndexChange(snap.x, snap.y, snap.z, tile.zone_ids, {});
                removals.push_back(index);
                m_lastUndoStructural = true;
            }
            continue;
        }

        if (!snap.existed) continue;

        OtbmTile tile;
        tile.x = static_cast<uint16_t>(snap.x);
        tile.y = static_cast<uint16_t>(snap.y);
        tile.z = static_cast<uint8_t>(snap.z);
        tile.flags = snap.flags;
        applyZoneIndexChange(snap.x, snap.y, snap.z, {}, snap.zone_ids);
        tile.zone_ids = snap.zone_ids;
        tile.items = snap.items;
        tile.spawn_radius = snap.spawn_radius;
        const auto spawnKey = posKey3d(snap.x,snap.y,snap.z);
        if (snap.monsterChoices.isEmpty()) m_canary.monsterChoices.remove(spawnKey);
        else m_canary.monsterChoices[spawnKey] = snap.monsterChoices;
        if (snap.npcRadius <= 0) m_canary.npcSpawnRadius.remove(spawnKey);
        else m_canary.npcSpawnRadius[spawnKey] = snap.npcRadius;
        tile.creature_name = snap.creature_name;
        tile.creature_spawntime = snap.creature_spawntime;
        tile.creature_is_npc = snap.creature_is_npc;
        tile.creature_direction = snap.creature_direction;
        tile.is_house = snap.is_house;
        tile.house_id = snap.house_id;
        if (snap.spawn_radius > 0 || !snap.creature_name.isEmpty())
            m_spawnsModified = true;
        if (m_housesXmlLoaded && snap.is_house) m_housesModified = true;
        for (const OtbmMapItem &item : tile.items) m_itemCount += countItems(item);
        m_posIndex.insert(key, static_cast<int>(m_tiles.size()));
        m_tiles.push_back(std::move(tile));
        m_lastUndoStructural = true;
    }

    if (!removals.empty()) {
        std::sort(removals.begin(), removals.end(), std::greater<int>());
        removals.erase(std::unique(removals.begin(), removals.end()), removals.end());
        for (int index : removals) {
            const int lastIndex = static_cast<int>(m_tiles.size()) - 1;
            if (index < 0 || index > lastIndex) continue;

            const OtbmTile &removed = m_tiles[static_cast<size_t>(index)];
            m_posIndex.erase(posKey3d(removed.x, removed.y, removed.z));

            if (index != lastIndex) {
                m_tiles[static_cast<size_t>(index)] = std::move(m_tiles.back());
                const OtbmTile &moved = m_tiles[static_cast<size_t>(index)];
                m_posIndex.insert(posKey3d(moved.x, moved.y, moved.z), index);
                m_lastAffected.push_back({moved.x, moved.y, moved.z});
            }
            m_tiles.pop_back();
        }
    }
}

bool OtbmReader::undo()
{
    if (m_undoStack.empty()) return false;
    UndoAction action = std::move(m_undoStack.back());
    m_undoStack.pop_back();
    m_undoBytes -= action.bytes;
    ++m_editOperationCount;
    m_changedTileCount += static_cast<qint64>(action.tiles.size());
    emit activityOperation(QStringLiteral("undo"), static_cast<qint64>(action.tiles.size()));

    UndoAction redoAction;
    redoAction.tiles.reserve(action.tiles.size());
    for (const TileSnapshot &snap : action.tiles)
        redoAction.tiles.push_back(currentSnapshot(snap.x, snap.y, snap.z));
    for (const auto &snap : action.houses)
        if (const OtbmHouse *house = houseById(static_cast<int>(snap.id)))
            redoAction.houses.push_back({snap.id, house->entryX, house->entryY, house->entryZ});
    restoreDefinitions(action, redoAction);
    redoAction.bytes = estimateActionBytes(redoAction);
    m_redoBytes += redoAction.bytes;
    m_redoStack.push_back(std::move(redoAction));
    trimRedoHistory();
    trimHistoryMemory();

    m_lastAffected.clear();
    restoreSnapshots(action.tiles);
    restoreHouseSnapshots(action.houses);
    for (const TileSnapshot &snap : action.tiles)
        m_lastAffected.push_back({ snap.x, snap.y, snap.z });
    emit tilesMoved(false);
    emit mapChanged();
    return true;
}

bool OtbmReader::redo()
{
    if (m_redoStack.empty()) return false;
    UndoAction action = std::move(m_redoStack.back());
    m_redoStack.pop_back();
    m_redoBytes -= action.bytes;
    ++m_editOperationCount;
    m_changedTileCount += static_cast<qint64>(action.tiles.size());
    emit activityOperation(QStringLiteral("redo"), static_cast<qint64>(action.tiles.size()));

    UndoAction undoAction;
    undoAction.tiles.reserve(action.tiles.size());
    for (const TileSnapshot &snap : action.tiles)
        undoAction.tiles.push_back(currentSnapshot(snap.x, snap.y, snap.z));
    for (const auto &snap : action.houses)
        if (const OtbmHouse *house = houseById(static_cast<int>(snap.id)))
            undoAction.houses.push_back({snap.id, house->entryX, house->entryY, house->entryZ});
    restoreDefinitions(action, undoAction);
    undoAction.bytes = estimateActionBytes(undoAction);
    m_undoBytes += undoAction.bytes;
    m_undoStack.push_back(std::move(undoAction));
    trimUndoHistory();
    trimHistoryMemory();

    m_lastAffected.clear();
    restoreSnapshots(action.tiles);
    restoreHouseSnapshots(action.houses);
    for (const TileSnapshot &snap : action.tiles)
        m_lastAffected.push_back({ snap.x, snap.y, snap.z });
    emit tilesMoved(false);
    emit mapChanged();
    return true;
}

QVariantMap OtbmReader::importFile(const QString &path, int offsetX, int offsetY,
                                   int offsetZ,
                                   bool importHouses, bool importSpawns,
                                   int collisionMode)
{
    QVariantMap result;
    result.insert(QStringLiteral("success"), false);
    result.insert(QStringLiteral("importedTiles"), 0);
    result.insert(QStringLiteral("discardedTiles"), 0);
    result.insert(QStringLiteral("mergedTiles"), 0);

    if (!m_loaded) {
        result.insert(QStringLiteral("error"), QStringLiteral("No destination map is loaded"));
        return result;
    }
    if (offsetZ < -15 || offsetZ > 15
        || collisionMode < 0 || collisionMode > 2) {
        result.insert(QStringLiteral("error"),
                      QStringLiteral("Invalid import options"));
        return result;
    }
    if (path.isEmpty() || QFileInfo(path).absoluteFilePath() == QFileInfo(m_filePath).absoluteFilePath()) {
        result.insert(QStringLiteral("error"),
                      path.isEmpty() ? QStringLiteral("No map file selected")
                                     : QStringLiteral("The source and destination map must be different"));
        return result;
    }

    OtbmReader source;
    source.setItemTypes(m_itemTypes);
    if (!source.loadFile(path)) {
        result.insert(QStringLiteral("error"), source.errorString());
        return result;
    }
    if (isCanaryFormat() != source.isCanaryFormat()) {
        result.insert(QStringLiteral("error"), QStringLiteral("Canary and classic maps use different item IDs. Choose a map with a matching format."));
        return result;
    }
    if (importSpawns && isCanaryFormat()
        && (!m_canary.npcXmlLoaded || !source.m_canary.npcXmlLoaded)) {
        result.insert(QStringLiteral("error"), QStringLiteral("Cannot import unread NPC XML. Correct the XML files and reload the maps first."));
        return result;
    }
    if ((importSpawns && (!m_spawnsXmlLoaded || !source.m_spawnsXmlLoaded))
        || (importHouses && (!m_housesXmlLoaded || !source.m_housesXmlLoaded))) {
        result.insert(QStringLiteral("error"),
                      QStringLiteral("Cannot import unread XML data. Correct the XML files and reload the maps first."));
        return result;
    }

    QVariantMap zoneMapping;
    QSet<int> used = m_reservedZoneIds;
    for (auto it = m_zoneNames.cbegin(); it != m_zoneNames.cend(); ++it) used.insert(it.key());
    for (const auto &id : zoneIds()) used.insert(id.toInt());
    for (const auto &id : source.zoneIds()) {
        const int from = id.toInt();
        int to = from;
        if (used.contains(to)) {
            to = 1;
            while (to <= 65535 && used.contains(to)) ++to;
        }
        if (to > 65535) {
            result["error"] = "No free ZoneID for map import";
            return result;
        }
        used.insert(to);
        zoneMapping[QString::number(from)] = to;
    }
    invalidateZoneIndex();
    beginUndoGroup();

    const auto importedEntry = [offsetX, offsetY, offsetZ](const OtbmHouse &house) {
        const std::array<int, 3> none{0, 0, 0};
        if (std::array<int, 3>{house.entryX, house.entryY, house.entryZ} == none) return none;
        const std::array<int, 3> moved{
            house.entryX + offsetX, house.entryY + offsetY, house.entryZ + offsetZ};
        return validPosition(moved[0], moved[1], moved[2]) ? moved : none;
    };
    QHash<uint32_t, uint32_t> townIds;
    QHash<uint32_t, uint32_t> houseIds;
    auto nextTownId = [this]() {
        uint32_t id = 1;
        for (const OtbmTown &town : m_towns) id = std::max(id, town.id + 1);
        return id;
    };
    auto nextHouseId = [this]() {
        uint32_t id = 1;
        for (const OtbmHouse &house : m_houses) id = std::max(id, house.id + 1);
        return id;
    };

    if (importHouses) {
        for (const OtbmTown &sourceTown : source.m_towns) {
            auto current = std::find_if(m_towns.begin(), m_towns.end(),
                                        [&sourceTown](const OtbmTown &town) {
                                            return town.id == sourceTown.id;
                                        });
            uint32_t targetId = sourceTown.id;
            if (current != m_towns.end()) {
                if (current->name == sourceTown.name) {
                    townIds.insert(sourceTown.id, current->id);
                    continue;
                }
                targetId = nextTownId();
            }

            OtbmTown town = sourceTown;
            town.id = targetId;
            const int x = static_cast<int>(town.temple_x) + offsetX;
            const int y = static_cast<int>(town.temple_y) + offsetY;
            const int z = static_cast<int>(town.temple_z) + offsetZ;
            if (x >= 0 && x <= 65535 && y >= 0 && y <= 65535
                && z >= 0 && z <= 15) {
                town.temple_x = static_cast<uint16_t>(x);
                town.temple_y = static_cast<uint16_t>(y);
                town.temple_z = static_cast<uint8_t>(z);
            }
            m_currentGroup.townDefinitions.push_back({town, std::nullopt, m_towns.size()});
            m_towns.push_back(std::move(town));
            townIds.insert(sourceTown.id, targetId);
        }

        for (const OtbmHouse &sourceHouse : source.m_houses) {
            const int mappedTown = townIds.value(static_cast<uint32_t>(sourceHouse.townId),
                                                 static_cast<uint32_t>(sourceHouse.townId));
            auto current = std::find_if(m_houses.begin(), m_houses.end(),
                                        [&sourceHouse](const OtbmHouse &house) {
                                            return house.id == sourceHouse.id;
                                        });
            uint32_t targetId = sourceHouse.id;
            const auto [entryX, entryY, entryZ] = importedEntry(sourceHouse);
            if (current != m_houses.end()) {
                if (current->name == sourceHouse.name && current->townId == mappedTown) {
                    if (entryX != 0 || entryY != 0 || entryZ != 0) {
                        recordHouse(current->id);
                        current->entryX = entryX;
                        current->entryY = entryY;
                        current->entryZ = entryZ;
                    }
                    houseIds.insert(sourceHouse.id, current->id);
                    continue;
                }
                targetId = nextHouseId();
            }

            OtbmHouse house = sourceHouse;
            house.id = targetId;
            house.townId = mappedTown;
            house.entryX = entryX;
            house.entryY = entryY;
            house.entryZ = entryZ;
            m_currentGroup.houseDefinitions.push_back({house, std::nullopt, m_houses.size()});
            m_houses.push_back(std::move(house));
            houseIds.insert(sourceHouse.id, targetId);
        }
    }

    QSet<QString> waypointNames;
    for (const OtbmWaypoint &waypoint : m_waypoints) waypointNames.insert(waypoint.name);
    for (const OtbmWaypoint &sourceWaypoint : source.m_waypoints) {
        const int x = static_cast<int>(sourceWaypoint.x) + offsetX;
        const int y = static_cast<int>(sourceWaypoint.y) + offsetY;
        const int z = static_cast<int>(sourceWaypoint.z) + offsetZ;
        if (x < 0 || x > 65535 || y < 0 || y > 65535
            || z < 0 || z > 15) continue;

        OtbmWaypoint waypoint = sourceWaypoint;
        waypoint.x = static_cast<uint16_t>(x);
        waypoint.y = static_cast<uint16_t>(y);
        waypoint.z = static_cast<uint8_t>(z);
        const QString baseName = waypoint.name;
        int suffix = 2;
        while (waypointNames.contains(waypoint.name))
            waypoint.name = QStringLiteral("%1 (%2)").arg(baseName).arg(suffix++);
        waypointNames.insert(waypoint.name);
        m_currentGroup.waypointDefinitions.push_back({waypoint, std::nullopt, m_waypoints.size()});
        m_waypoints.push_back(std::move(waypoint));
    }

    std::function<void(OtbmMapItem &)> adjustItem = [&](OtbmMapItem &item) {
        if (item.extra && item.extra->has_teleport) {
            const int x = static_cast<int>(item.extra->tele_x) + offsetX;
            const int y = static_cast<int>(item.extra->tele_y) + offsetY;
            const int z = static_cast<int>(item.extra->tele_z) + offsetZ;
            if (x >= 0 && x <= 65535 && y >= 0 && y <= 65535
                && z >= 0 && z <= 15) {
                item.extra->tele_x = static_cast<uint16_t>(x);
                item.extra->tele_y = static_cast<uint16_t>(y);
                item.extra->tele_z = static_cast<uint8_t>(z);
            } else {
                item.extra->has_teleport = false;
            }
        }
        if (item.children())
            for (OtbmMapItem &child : *item.children()) adjustItem(child);
    };

    const auto isGround = [this](const OtbmMapItem &item) {
        return item.is_ground || m_itemTypes.grounds.test(item.server_id);
    };
    int importedTiles = 0;
    int discardedTiles = 0;
    int mergedTiles = 0;
    for (const OtbmTile &sourceTile : source.m_tiles) {
        const int x = static_cast<int>(sourceTile.x) + offsetX;
        const int y = static_cast<int>(sourceTile.y) + offsetY;
        const int z = static_cast<int>(sourceTile.z) + offsetZ;
        if (x < 0 || x > 65535 || y < 0 || y > 65535 || z < 0 || z > 15) {
            ++discardedTiles;
            continue;
        }

        const quint64 key = posKey3d(x, y, z);
        auto destination = m_posIndex.find(key);
        if (destination != m_posIndex.end() && collisionMode == 0) {
            ++discardedTiles;
            continue;
        }

        OtbmTile tile = sourceTile;
        tile.zone_ids.clear();for(auto id:sourceTile.zone_ids.values())tile.zone_ids.add(uint16_t(zoneMapping.value(QString::number(id)).toInt()));
        tile.x = static_cast<uint16_t>(x);
        tile.y = static_cast<uint16_t>(y);
        tile.z = static_cast<uint8_t>(z);
        if (importHouses && tile.is_house) {
            const uint32_t mapped = houseIds.value(tile.house_id, 0);
            tile.house_id = mapped;
            tile.is_house = mapped != 0;
        } else {
            tile.house_id = 0;
            tile.is_house = false;
        }
        if (!importSpawns) {
            tile.spawn_radius = 0;
            tile.creature_name.clear();
            tile.creature_spawntime = 60;
            tile.creature_is_npc = false;
            tile.creature_direction = 0;
        }
        for (OtbmMapItem &item : tile.items) adjustItem(item);

        recordTile(x, y, z);
        if (destination != m_posIndex.end() && collisionMode == 2) {
            OtbmTile &old = m_tiles[static_cast<size_t>(destination.value())];
            old.flags |= tile.flags;
            for (auto id : tile.zone_ids.values()) old.zone_ids.add(id);
            old.items.reserve(old.items.size() + tile.items.size());
            for (OtbmMapItem &item : tile.items) {
                m_itemCount += countItems(item);
                const bool ground = isGround(item);
                if (ground && !old.items.empty() && isGround(old.items.front())) {
                    m_itemCount -= countItems(old.items.front());
                    old.items.front() = std::move(item);
                } else {
                    old.items.insert(ground ? old.items.begin() : old.items.end(), std::move(item));
                }
            }
            if (tile.spawn_radius > 0)
                old.spawn_radius = tile.spawn_radius;
            if (!tile.creature_name.isEmpty()) {
                old.creature_name = tile.creature_name;
                old.creature_spawntime = tile.creature_spawntime;
                old.creature_is_npc = tile.creature_is_npc;
                old.creature_direction = tile.creature_direction;
            }
            if (tile.is_house) {
                old.is_house = true;
                old.house_id = tile.house_id;
            }
            ++mergedTiles;
        } else if (destination != m_posIndex.end()) {
            OtbmTile &old = m_tiles[static_cast<size_t>(destination.value())];
            for (const OtbmMapItem &item : old.items) m_itemCount -= countItems(item);
            old = std::move(tile);
            for (const OtbmMapItem &item : old.items) m_itemCount += countItems(item);
        } else {
            for (const OtbmMapItem &item : tile.items) m_itemCount += countItems(item);
            m_posIndex.insert(key, static_cast<int>(m_tiles.size()));
            m_tiles.push_back(std::move(tile));
        }
        if (importSpawns && isCanaryFormat()) {
            const auto sourceKey = posKey3d(sourceTile.x,sourceTile.y,sourceTile.z);
            if (!sourceTile.creature_name.isEmpty() || collisionMode != 2) {
                const auto choices = source.m_canary.monsterChoices.value(sourceKey);
                if (choices.isEmpty()) m_canary.monsterChoices.remove(key);
                else m_canary.monsterChoices[key] = choices;
            }
            const int radius = source.m_canary.npcSpawnRadius.value(sourceKey);
            if (radius > 0) m_canary.npcSpawnRadius[key] = radius;
            else if (collisionMode != 2) m_canary.npcSpawnRadius.remove(key);
        }
        ++importedTiles;
        m_width = static_cast<uint16_t>(std::clamp<int>(x + 1, m_width, 65535));
        m_height = static_cast<uint16_t>(std::clamp<int>(y + 1, m_height, 65535));
    }
    endUndoGroup();

    if (importSpawns && source.m_spawnsXmlLoaded) {
        m_spawnsXmlLoaded = true;
        m_spawnsModified = true;
    }
    if (importHouses && source.m_housesXmlLoaded) {
        m_housesXmlLoaded = true;
        m_housesModified = true;
    }

    result.insert(QStringLiteral("success"), true);
    result.insert(QStringLiteral("importedTiles"), importedTiles);
    result.insert(QStringLiteral("discardedTiles"), discardedTiles);
    result.insert(QStringLiteral("mergedTiles"), mergedTiles);
    if(!zoneMapping.isEmpty())m_numberedZonesEnabled=true;
    if (canNameZones()) {
        bool namesImported = false;
        for (auto it = zoneMapping.cbegin(); it != zoneMapping.cend(); ++it) {
            const QString name = source.zoneName(it.key().toInt());
            const int id = it.value().toInt();
            if (name.isEmpty() || zoneAreas(id).isEmpty()) continue;
            m_zoneNames.insert(id, name);
            namesImported = true;
        }
        if (namesImported) {
            setDirty(true);
            emit zoneNamesChanged();
        }
    }
    result["zoneIdMapping"]=zoneMapping;emit zonesImported(path,zoneMapping);
    result.insert(QStringLiteral("towns"), static_cast<int>(townIds.size()));
    result.insert(QStringLiteral("houses"), static_cast<int>(houseIds.size()));
    return result;
}

QVariantMap OtbmReader::cleanupMap(const QSet<uint16_t> &validServerIds,
                                   bool removeInvalidItems,
                                   bool removeEmptyTiles,
                                   bool clearInvalidHouses,
                                   bool clearDuplicateUniqueIds,
                                   bool removeUnusedHouses)
{
    QVariantMap result;
    int removedItems = 0;
    int removedTiles = 0;
    int clearedHouseTiles = 0;
    int clearedUniqueIds = 0;
    int removedHouses = 0;
    if (!m_loaded) {
        result.insert(QStringLiteral("success"), false);
        result.insert(QStringLiteral("error"), QStringLiteral("No map is loaded"));
        return result;
    }

    QSet<uint32_t> validHouseIds;
    for (const OtbmHouse &house : m_houses) validHouseIds.insert(house.id);

    std::function<int(std::vector<OtbmMapItem> &)> removeInvalid;
    removeInvalid = [&](std::vector<OtbmMapItem> &items) {
        int removed = 0;
        for (auto item = items.begin(); item != items.end();) {
            if (!validServerIds.contains(item->server_id)) {
                removed += countItems(*item);
                item = items.erase(item);
                continue;
            }
            if (item->children()) removed += removeInvalid(*item->children());
            ++item;
        }
        return removed;
    };

    QSet<uint16_t> usedUniqueIds;
    std::function<int(std::vector<OtbmMapItem> &)> clearDuplicateIds;
    clearDuplicateIds = [&](std::vector<OtbmMapItem> &items) {
        int cleared = 0;
        for (OtbmMapItem &item : items) {
            if (item.uniqueId() != 0) {
                if (usedUniqueIds.contains(item.uniqueId())) {
                    item.setUniqueId(0);
                    ++cleared;
                } else {
                    usedUniqueIds.insert(item.uniqueId());
                }
            }
            if (item.children()) cleared += clearDuplicateIds(*item.children());
        }
        return cleared;
    };

    beginUndoGroup();
    for (OtbmTile &tile : m_tiles) {
        bool recorded = false;
        if (removeInvalidItems) {
            std::vector<OtbmMapItem> probe(tile.items.begin(), tile.items.end());
            const int count = removeInvalid(probe);
            if (count > 0) {
                recordTile(tile.x, tile.y, tile.z);
                recorded = true;
                tile.items = std::move(probe);
                m_itemCount -= count;
                removedItems += count;
            }
        }
        if (clearDuplicateUniqueIds) {
            std::vector<OtbmMapItem> probe(tile.items.begin(), tile.items.end());
            const int count = clearDuplicateIds(probe);
            if (count > 0) {
                if (!recorded) recordTile(tile.x, tile.y, tile.z);
                recorded = true;
                tile.items = std::move(probe);
                clearedUniqueIds += count;
            }
        }
        if (clearInvalidHouses && tile.is_house
            && !validHouseIds.contains(tile.house_id)) {
            if (!recorded) recordTile(tile.x, tile.y, tile.z);
            tile.is_house = false;
            tile.house_id = 0;
            ++clearedHouseTiles;
            m_housesModified = true;
        }
    }

    if (removeEmptyTiles) {
        const auto isEmptyTile = [](const OtbmTile &tile) {
            return tile.items.empty() && tile.creature_name.isEmpty() && tile.spawn_radius == 0
                && !tile.is_house && tile.flags == 0 && tile.zone_ids.empty();
        };
        // recordTile() looks tiles up by index, so every snapshot must precede the first removal.
        for (const OtbmTile &tile : m_tiles)
            if (isEmptyTile(tile)) recordTile(tile.x, tile.y, tile.z);
        removedTiles = static_cast<int>(std::erase_if(m_tiles, isEmptyTile));
        if (removedTiles > 0) {
            rebuildPosIndex();
            emit tilesMoved(true);
        }
    }

    if (removeUnusedHouses) {
        QSet<uint32_t> usedHouseIds;
        for (const OtbmTile &tile : m_tiles)
            if (tile.is_house && tile.house_id != 0)
                usedHouseIds.insert(tile.house_id);
        for (size_t index = m_houses.size(); index-- > 0;) {
            if (usedHouseIds.contains(m_houses[index].id)) continue;
            removeHouseDefinition(index);
            ++removedHouses;
        }
    }
    endUndoGroup();

    result.insert(QStringLiteral("success"), true);
    result.insert(QStringLiteral("removedItems"), removedItems);
    result.insert(QStringLiteral("removedTiles"), removedTiles);
    result.insert(QStringLiteral("clearedHouseTiles"), clearedHouseTiles);
    result.insert(QStringLiteral("clearedUniqueIds"), clearedUniqueIds);
    result.insert(QStringLiteral("removedHouses"), removedHouses);
    return result;
}

void OtbmReader::recordHouse(uint32_t id)
{
    const OtbmHouse *house = houseById(static_cast<int>(id));
    if (!house) return;
    if (m_undoGrouping) {
        // A mouse stroke can move the same exit through many tiles. Undo
        // must restore the position before the stroke, not an intermediate one.
        for (const auto &snapshot : m_currentGroup.houses)
            if (snapshot.id == id) return;
        m_currentGroup.houses.push_back({id, house->entryX, house->entryY, house->entryZ});
    } else {
        UndoAction action;
        action.houses.push_back({id, house->entryX, house->entryY, house->entryZ});
        pushUndo(std::move(action));
    }
}

void OtbmReader::restoreHouseSnapshots(
    const std::vector<UndoAction::HouseSnapshot> &snapshots)
{
    for (const auto &snapshot : snapshots)
        if (OtbmHouse *house = houseById(static_cast<int>(snapshot.id))) {
            house->entryX = snapshot.entryX;
            house->entryY = snapshot.entryY;
            house->entryZ = snapshot.entryZ;
            m_housesModified = true;
        }
}

void OtbmReader::removeHouseDefinition(size_t index)
{
    OtbmHouse house = std::move(m_houses[index]);
    m_houses.erase(m_houses.begin() + static_cast<std::ptrdiff_t>(index));
    m_currentGroup.houseDefinitions.push_back({house, house, index});
    m_housesModified = true;
}

/** Reverts the recorded additions and removals, newest first, and records their opposites in `inverse`. */
void OtbmReader::restoreDefinitions(const UndoAction &action, UndoAction &inverse)
{
    const auto restore = [](auto &list, const auto &snapshots, auto &opposites, auto matches) {
        for (auto snapshot = snapshots.crbegin(); snapshot != snapshots.crend(); ++snapshot) {
            const auto current = std::find_if(list.begin(), list.end(),
                [&](const auto &definition) { return matches(definition, snapshot->key); });
            if (current != list.end()) {
                const size_t index = static_cast<size_t>(current - list.begin());
                opposites.push_back({snapshot->key, *current, index});
                if (snapshot->before)
                    *current = *snapshot->before;
                else
                    list.erase(current);
            } else if (snapshot->before) {
                const size_t index = std::min(snapshot->index, list.size());
                opposites.push_back({snapshot->key, std::nullopt, index});
                list.insert(list.begin() + static_cast<std::ptrdiff_t>(index), *snapshot->before);
            }
        }
    };
    const auto sameId = [](const auto &left, const auto &right) { return left.id == right.id; };
    const auto sameName = [](const auto &left, const auto &right) { return left.name == right.name; };
    restore(m_towns, action.townDefinitions, inverse.townDefinitions, sameId);
    restore(m_houses, action.houseDefinitions, inverse.houseDefinitions, sameId);
    restore(m_waypoints, action.waypointDefinitions, inverse.waypointDefinitions, sameName);
    if (!action.houseDefinitions.empty()) m_housesModified = true;
}

bool OtbmReader::saveFile(const QString &path)
{
    const bool result = saveFileInternal(path, false);
    emit activitySave(false, result);
    return result;
}

struct OtbmReader::RecoverySnapshot {
    QString error;
    decltype(OtbmReader::m_tiles) tiles;
    decltype(OtbmReader::m_itemTypes) itemTypes;
    decltype(OtbmReader::m_towns) towns;
    decltype(OtbmReader::m_waypoints) waypoints;
    decltype(OtbmReader::m_houses) houses;
    bool numberedZonesEnabled;
    decltype(OtbmReader::m_otbmVersion) otbmVersion;
    decltype(OtbmReader::m_width) width;
    decltype(OtbmReader::m_height) height;
    decltype(OtbmReader::m_otbItemsMajor) otbItemsMajor;
    decltype(OtbmReader::m_otbItemsMinor) otbItemsMinor;
    decltype(OtbmReader::m_description) description;
    decltype(OtbmReader::m_spawnFile) spawnFile;
    decltype(OtbmReader::m_houseFile) houseFile;
    decltype(OtbmReader::m_descriptionOriginal) descriptionOriginal;
    decltype(OtbmReader::m_spawnFileOriginal) spawnFileOriginal;
    decltype(OtbmReader::m_houseFileOriginal) houseFileOriginal;
    decltype(OtbmReader::m_canary) canary;
    QMap<int, QString> zoneNames;
    bool zoneNamesLoaded;
    decltype(OtbmReader::m_spawnsXmlLoaded) spawnsXmlLoaded;
    decltype(OtbmReader::m_housesXmlLoaded) housesXmlLoaded;
    decltype(OtbmReader::m_spawnsModified) spawnsModified;
    decltype(OtbmReader::m_housesModified) housesModified;
    decltype(OtbmReader::m_itemCount) itemCount;
    decltype(OtbmReader::m_loaded) loaded;
    decltype(OtbmReader::m_filePath) filePath;
};

std::shared_ptr<OtbmReader::RecoverySnapshot> OtbmReader::createRecoverySnapshot() const
{
    auto snapshot = std::make_shared<RecoverySnapshot>();
    if (!m_loaded) { snapshot->error = QStringLiteral("No loaded map to save"); return snapshot; }
    if (!allSidecarsLoaded()) {
        snapshot->error = QStringLiteral("Cannot create recovery data while a map XML file is unread. Correct the XML file and reload the map first.");
        return snapshot;
    }
    // Item extras and nested containers have deep-copy semantics. No history,
    // position index or live QObject crosses the worker boundary.
    snapshot->tiles = m_tiles;
    snapshot->itemTypes = m_itemTypes;
    snapshot->towns = m_towns;
    snapshot->waypoints = m_waypoints;
    snapshot->houses = m_houses;
    // Recovery must retain zones even when regular output is set to TFS mode.
    snapshot->numberedZonesEnabled = m_numberedZonesEnabled || std::any_of(
        m_tiles.begin(), m_tiles.end(), [](const auto &tile) { return !tile.zone_ids.empty(); });
    snapshot->otbmVersion = m_otbmVersion;
    snapshot->width = m_width;
    snapshot->height = m_height;
    snapshot->otbItemsMajor = m_otbItemsMajor;
    snapshot->otbItemsMinor = m_otbItemsMinor;
    snapshot->description = m_description;
    snapshot->spawnFile = m_spawnFile;
    snapshot->houseFile = m_houseFile;
    snapshot->descriptionOriginal = m_descriptionOriginal;
    snapshot->spawnFileOriginal = m_spawnFileOriginal;
    snapshot->houseFileOriginal = m_houseFileOriginal;
    snapshot->canary = m_canary;
    snapshot->zoneNames = m_zoneNames;
    snapshot->zoneNamesLoaded = m_zoneNamesLoaded;
    snapshot->spawnsXmlLoaded = m_spawnsXmlLoaded;
    snapshot->housesXmlLoaded = m_housesXmlLoaded;
    snapshot->spawnsModified = m_spawnsModified;
    snapshot->housesModified = m_housesModified;
    snapshot->itemCount = m_itemCount;
    snapshot->loaded = m_loaded;
    snapshot->filePath = m_filePath;
    return snapshot;
}

QString OtbmReader::writeRecoverySnapshot(std::shared_ptr<RecoverySnapshot> snapshot, const QString &path)
{
    if (!snapshot->error.isEmpty()) return snapshot->error;
    OtbmReader writer;
    writer.m_tiles = std::move(snapshot->tiles);
    writer.m_itemTypes = std::move(snapshot->itemTypes);
    writer.m_towns = std::move(snapshot->towns);
    writer.m_waypoints = std::move(snapshot->waypoints);
    writer.m_houses = std::move(snapshot->houses);
    writer.m_numberedZonesEnabled = snapshot->numberedZonesEnabled;
    writer.m_otbmVersion = std::move(snapshot->otbmVersion);
    writer.m_width = std::move(snapshot->width);
    writer.m_height = std::move(snapshot->height);
    writer.m_otbItemsMajor = std::move(snapshot->otbItemsMajor);
    writer.m_otbItemsMinor = std::move(snapshot->otbItemsMinor);
    writer.m_description = std::move(snapshot->description);
    writer.m_spawnFile = std::move(snapshot->spawnFile);
    writer.m_houseFile = std::move(snapshot->houseFile);
    writer.m_descriptionOriginal = std::move(snapshot->descriptionOriginal);
    writer.m_spawnFileOriginal = std::move(snapshot->spawnFileOriginal);
    writer.m_houseFileOriginal = std::move(snapshot->houseFileOriginal);
    writer.m_canary = std::move(snapshot->canary);
    writer.m_zoneNames = std::move(snapshot->zoneNames);
    writer.m_zoneNamesLoaded = snapshot->zoneNamesLoaded;
    writer.m_spawnsXmlLoaded = std::move(snapshot->spawnsXmlLoaded);
    writer.m_housesXmlLoaded = std::move(snapshot->housesXmlLoaded);
    writer.m_spawnsModified = std::move(snapshot->spawnsModified);
    writer.m_housesModified = std::move(snapshot->housesModified);
    writer.m_itemCount = std::move(snapshot->itemCount);
    writer.m_loaded = std::move(snapshot->loaded);
    writer.m_filePath = std::move(snapshot->filePath);
    writer.rebuildPosIndex();
    return writer.saveRecoveryFile(path) ? QString() : writer.errorString();
}

bool OtbmReader::allSidecarsLoaded() const
{
    return m_spawnsXmlLoaded && m_housesXmlLoaded
        && (!isCanaryFormat() || (m_canary.npcXmlLoaded && m_zoneNamesLoaded));
}

bool OtbmReader::saveRecoveryFile(const QString &path)
{
    if (!allSidecarsLoaded()) {
        setError(QStringLiteral("Cannot create recovery data while a map XML file is unread. Correct the XML file and reload the map first."));
        return false;
    }
    const bool oldNumberedZones = m_numberedZonesEnabled;
    const QString oldFilePath = m_filePath;
    const QString oldSpawnFile = m_spawnFile;
    const QString oldHouseFile = m_houseFile;
    const QString oldDescription = m_description;
    const bool oldDirty = m_dirty;
    const bool oldSpawnsLoaded = m_spawnsXmlLoaded;
    const bool oldHousesLoaded = m_housesXmlLoaded;
    const bool oldSpawnsModified = m_spawnsModified;
    const bool oldHousesModified = m_housesModified;
    const OtbmCanarySidecars oldCanary = m_canary;

    const QString base = QFileInfo(path).completeBaseName();
    m_spawnFile = base + QStringLiteral(".spawn.xml");
    m_houseFile = base + QStringLiteral(".house.xml");
    if (isCanaryFormat()) {
        m_canary.npcFile = base + QStringLiteral(".npc.xml");
        m_canary.npcFileOriginal.clear();
        m_canary.zoneFile = base + QStringLiteral(".zones.xml");
        m_canary.zoneFileOriginal.clear();
    }
    m_numberedZonesEnabled = m_numberedZonesEnabled || std::any_of(
        m_tiles.begin(), m_tiles.end(), [](const auto &tile) { return !tile.zone_ids.empty(); });
    const bool result = saveFileInternal(path, true);
    m_numberedZonesEnabled = oldNumberedZones;

    m_filePath = oldFilePath;
    m_spawnFile = oldSpawnFile;
    m_houseFile = oldHouseFile;
    m_description = oldDescription;
    m_dirty = oldDirty;
    m_spawnsXmlLoaded = oldSpawnsLoaded;
    m_housesXmlLoaded = oldHousesLoaded;
    m_spawnsModified = oldSpawnsModified;
    m_housesModified = oldHousesModified;
    m_canary = oldCanary;
    emit activitySave(true, result);
    return result;
}

void OtbmReader::adoptRecoveryIdentity(const QString &originalPath,
                                       const QString &spawnFile,
                                       const QString &houseFile,
                                       const QString &npcFile, const QString &zoneFile)
{
    if (m_filePath != originalPath) {
        m_filePath = originalPath;
        emit filePathChanged();
    }
    m_spawnFile = spawnFile;
    m_houseFile = houseFile;
    if (isCanaryFormat()) {
        m_canary.npcFile = npcFile; m_canary.npcFileOriginal.clear();
        m_canary.zoneFile = zoneFile; m_canary.zoneFileOriginal.clear();
        if (!originalPath.isEmpty() && (!npcFile.isEmpty() || !zoneFile.isEmpty())) {
            // Older recovery files may contain empty replacements for XML the
            // original document could not read. Keep those originals protected.
            OtbmReader original;
            original.m_otbmVersion = m_otbmVersion;
            if (!npcFile.isEmpty()) {
                original.m_spawnFile = spawnFile;
                original.m_canary.npcFile = npcFile;
                original.loadSpawnsXml(originalPath);
                original.loadNpcXml(originalPath);
                m_canary.npcXmlLoaded &= original.m_canary.npcXmlLoaded;
            }
            if (!zoneFile.isEmpty()) {
                original.m_canary.zoneFile = zoneFile;
                original.loadZonesXml(originalPath);
                m_zoneNamesLoaded &= original.m_zoneNamesLoaded;
            }
        }
    }
    setDirty(true);
    emit mapChanged();
}

bool OtbmReader::saveFileInternal(const QString &path, bool recoveryMode)
{
    if (!m_loaded) {
        setError(QStringLiteral("No loaded map to save"));
        return false;
    }

    const bool legacy = m_otbmVersion == static_cast<uint32_t>(OtbmVersion::V1);
    const bool canary = isCanaryFormat();
    if (legacy) {
        QString error;
        for (const OtbmTile &tile : m_tiles) {
            for (const OtbmMapItem &item : tile.items) {
                if (!validateLegacyItem(item, m_itemTypes, error)) {
                    setError(error);
                    return false;
                }
            }
        }
    }

    const QString oldSpawnFile = m_spawnFile;
    const QString oldHouseFile = m_houseFile;
    const QString oldDescription = m_description;
    const QString oldNpcFile = m_canary.npcFile;
    const QString oldZoneFile = m_canary.zoneFile;
    auto restoreDocumentMetadata = [this, &oldSpawnFile, &oldHouseFile, &oldDescription,
                                    &oldNpcFile, &oldZoneFile]() {
        m_spawnFile = oldSpawnFile;
        m_houseFile = oldHouseFile;
        m_description = oldDescription;
        m_canary.npcFile = oldNpcFile;
        m_canary.zoneFile = oldZoneFile;
    };

    const auto normalizedTarget = [](const QString &path) {
        const QFileInfo file(path);
        const QString canonical = file.canonicalFilePath();
        if (!canonical.isEmpty()) return canonical;
        const QString parent = file.dir().canonicalPath();
        return QDir::cleanPath(parent.isEmpty() ? file.absoluteFilePath()
                                               : QDir(parent).filePath(file.fileName()));
    };
    // Save As must keep the source map, its sidecars and their backups intact.
    constexpr auto pathCase = Qt::CaseInsensitive;
    const bool saveAs = !recoveryMode && !m_filePath.isEmpty()
        && normalizedTarget(path).compare(normalizedTarget(m_filePath), pathCase) != 0;
    if (saveAs && !allSidecarsLoaded()) {
        setError(QStringLiteral("Cannot copy a map while its XML files are unread. Correct the XML and reload the map first."));
        return false;
    }
    // Replace only the editor stamp; retain the mapper's description below it.
    const int firstNewline = m_description.indexOf(QLatin1Char('\n'));
    const QString firstLine = firstNewline < 0 ? m_description : m_description.left(firstNewline);
    if (firstLine.startsWith(QStringLiteral("Saved with Remere's Map Editor"))
        || firstLine.startsWith(QStringLiteral("Saved with Canary's Map Editor"))
        || firstLine == QStringLiteral("Created with Dewral Map Editor")
        || m_description.isEmpty()) {
        m_description = QStringLiteral("Saved with Dewral Map Editor")
            + (firstNewline < 0 ? QString() : m_description.mid(firstNewline));
    }
    QString spawnTarget;
    QString houseTarget;
    QString npcTarget;
    QString zoneTarget;
    QByteArray spawnData;
    QByteArray houseData;
    QByteArray npcData;
    QByteArray zoneData;
    if (!buildSpawnsXml(path, spawnTarget, spawnData)
        || !buildHousesXml(path, houseTarget, houseData)
        || (canary && !buildNpcXml(path, npcTarget, npcData))
        || !buildZonesXml(path, zoneTarget, zoneData)) {
        const QString error = m_errorString;
        restoreDocumentMetadata();
        setError(error);
        return false;
    }

    if (saveAs) {
        const QString backupSuffix = QStringLiteral(".bak");
        const QDir sourceDir = QFileInfo(m_filePath).dir();
        QStringList reservedPaths{normalizedTarget(m_filePath),
                                  normalizedTarget(m_filePath + backupSuffix)};
        for (const QString &name : {oldSpawnFile, oldHouseFile, oldNpcFile, oldZoneFile}) {
            if (name.isEmpty()) continue;
            const QString source = sourceDir.filePath(name);
            reservedPaths.append(normalizedTarget(source));
            reservedPaths.append(normalizedTarget(source + backupSuffix));
        }
        if (reservedPaths.contains(normalizedTarget(path), pathCase)
            || reservedPaths.contains(normalizedTarget(path + backupSuffix), pathCase)) {
            restoreDocumentMetadata();
            setError(QStringLiteral("The copy would overwrite an original map, XML or backup file"));
            return false;
        }
        reservedPaths.append(normalizedTarget(path));
        reservedPaths.append(normalizedTarget(path + backupSuffix));

        const QFileInfo destination(path);
        const QString base = destination.completeBaseName();
        const auto copySidecarName = [&](const QString &suffix) {
            for (int index = 0; ; ++index) {
                const QString name = base
                    + (index == 0 ? QString() : QStringLiteral("-%1").arg(index))
                    + suffix;
                const QString target = destination.dir().filePath(name);
                const QFileInfo sidecar(target);
                const QFileInfo backup(target + backupSuffix);
                const QString normalized = normalizedTarget(target);
                const QString normalizedBackup = normalizedTarget(backup.filePath());
                if (sidecar.exists() || sidecar.isSymLink() || backup.exists() || backup.isSymLink()
                    || reservedPaths.contains(normalized, pathCase)
                    || reservedPaths.contains(normalizedBackup, pathCase))
                    continue;
                reservedPaths.append(normalized);
                reservedPaths.append(normalizedBackup);
                return name;
            }
        };
        const auto renameSidecar = [&](QString &name, QString &target, const QString &suffix) {
            if (target.isEmpty()) return;
            name = copySidecarName(suffix);
            target = destination.dir().filePath(name);
        };
        renameSidecar(m_spawnFile, spawnTarget,
                      canary ? QStringLiteral("-monster.xml") : QStringLiteral("-spawn.xml"));
        renameSidecar(m_houseFile, houseTarget, QStringLiteral("-house.xml"));
        if (canary) {
            renameSidecar(m_canary.npcFile, npcTarget, QStringLiteral("-npc.xml"));
            renameSidecar(m_canary.zoneFile, zoneTarget, QStringLiteral("-zones.xml"));
        }
    }
    QStringList targets;
    for (const QString &target : {path, spawnTarget, houseTarget, npcTarget, zoneTarget}) {
        if (target.isEmpty()) continue;
        targets.append(normalizedTarget(target));
        if (!recoveryMode) targets.append(normalizedTarget(target + QStringLiteral(".bak")));
    }

    for (qsizetype i = 0; i < targets.size(); ++i) {
        for (qsizetype j = 0; j < i; ++j) {
            if (targets[i].compare(targets[j], pathCase) != 0) continue;
            restoreDocumentMetadata();
            setError(QStringLiteral("The OTBM, spawn, NPC, house, zone and backup files must use different paths"));
            return false;
        }
    }

    QSaveFile mapOutput(path);
    if (!mapOutput.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        restoreDocumentMetadata();
        setError(QStringLiteral("Cannot prepare map file: %1").arg(path));
        return false;
    }

    NodeWriter w(&mapOutput);

    w.raw(0); w.raw(0); w.raw(0); w.raw(0);

    w.start(static_cast<uint8_t>(OtbmNode::RootHeader));
    w.u32(m_otbmVersion);
    w.u16(m_width);
    w.u16(m_height);
    w.u32(m_otbItemsMajor);
    w.u32(m_otbItemsMinor);

    w.start(static_cast<uint8_t>(OtbmNode::MapData));

    if (!m_description.isEmpty()) {
        w.data(static_cast<uint8_t>(OtbmAttribute::Description));
        w.str(m_description, m_descriptionOriginal);
    }
    if (!m_spawnFile.isEmpty()) { w.data(static_cast<uint8_t>(OtbmAttribute::ExtSpawnFile)); w.str(m_spawnFile, m_spawnFileOriginal); }
    if (canary && !m_canary.npcFile.isEmpty()) { w.data(static_cast<uint8_t>(OtbmAttribute::ExtSpawnNpcFile)); w.str(m_canary.npcFile, m_canary.npcFileOriginal); }
    if (!m_houseFile.isEmpty()) { w.data(static_cast<uint8_t>(OtbmAttribute::ExtHouseFile)); w.str(m_houseFile, m_houseFileOriginal); }
    if (canary && !m_canary.zoneFile.isEmpty()) { w.data(static_cast<uint8_t>(OtbmAttribute::ExtZoneFile)); w.str(m_canary.zoneFile, m_canary.zoneFileOriginal); }

    quint64 activeArea = std::numeric_limits<quint64>::max();
    bool areaOpen = false;
    for (const OtbmTile &tile : m_tiles) {
        // Canary's editor never writes empty tiles. DME creates them for
        // spawn centers outside the ground; keep those only in the XML.
        if (canary && tile.items.empty() && !tile.is_house && tile.flags == 0
            && tile.zone_ids.empty()) continue;
        const int areaX = tile.x & 0xFF00;
        const int areaY = tile.y & 0xFF00;
        const quint64 area = posKey3d(areaX, areaY, tile.z);
        if (!areaOpen || area != activeArea) {
            if (areaOpen) w.end();
            activeArea = area;
            areaOpen = true;
            w.start(static_cast<uint8_t>(OtbmNode::TileArea));
            w.u16(static_cast<uint16_t>(areaX));
            w.u16(static_cast<uint16_t>(areaY));
            w.data(tile.z);
        }

        const bool house = tile.is_house;
        w.start(static_cast<uint8_t>(house ? OtbmNode::HouseTile : OtbmNode::Tile));
        w.data(static_cast<uint8_t>(tile.x & 0xFF));
        w.data(static_cast<uint8_t>(tile.y & 0xFF));
        if (house) {
            w.u32(tile.house_id);
        }
        // Canary stores zones in an OTBM_TILE_ZONE child node; RME-ZONES uses
        // TileFlags bit 0x40 followed by zero-terminated ids.
        const bool saveZones = m_numberedZonesEnabled && !tile.zone_ids.empty();
        const bool flagZones = saveZones && !canary;
        const uint32_t flags = (tile.flags & ~0x40u) | (flagZones ? 0x40u : 0u);
        if (flags != 0) {
            w.data(static_cast<uint8_t>(OtbmAttribute::TileFlags));
            w.u32(flags);
            if (flagZones) {
                for (auto id : tile.zone_ids.values()) w.u16(id);
                w.u16(0);
            }
        }

        size_t firstNode = 0;
        if (canary && !tile.items.empty()) {
            // Canary's editor stores a plain ground as the compact OTBM_ATTR_ITEM.
            const OtbmMapItem &ground = tile.items.front();
            if (ground.is_ground && !ground.extra && !ground.has_subtype_attribute && ground.count <= 1) {
                w.data(static_cast<uint8_t>(OtbmAttribute::Item));
                w.u16(ground.server_id);
                firstNode = 1;
            }
        }
        for (size_t i = firstNode; i < tile.items.size(); ++i) {
            writeMapItem(w, tile.items[i], legacy ? &m_itemTypes : nullptr);
        }
        if (saveZones && canary) {
            w.start(static_cast<uint8_t>(OtbmNode::TileZone));
            w.u16(static_cast<uint16_t>(tile.zone_ids.values().size()));
            for (auto id : tile.zone_ids.values()) w.u16(id);
            w.end();
        }
        w.end();
    }
    if (areaOpen) w.end();

    if (!m_towns.empty()) {
        w.start(static_cast<uint8_t>(OtbmNode::Towns));
        for (const OtbmTown &town : m_towns) {
            w.start(static_cast<uint8_t>(OtbmNode::Town));
            w.u32(town.id);
            w.str(town.name, town.name_original);
            w.u16(town.temple_x);
            w.u16(town.temple_y);
            w.data(town.temple_z);
            w.end();
        }
        w.end();
    }

    if (!m_waypoints.empty()) {
        w.start(static_cast<uint8_t>(OtbmNode::Waypoints));
        for (const OtbmWaypoint &wp : m_waypoints) {
            w.start(static_cast<uint8_t>(OtbmNode::Waypoint));
            w.str(wp.name, wp.name_original);
            w.u16(wp.x);
            w.u16(wp.y);
            w.data(wp.z);
            w.end();
        }
        w.end();
    }

    w.end();
    w.end();

    if (!w.finish()) {
        const QString error = w.errorString();
        mapOutput.cancelWriting();
        restoreDocumentMetadata();
        setError(QStringLiteral("Failed while writing map file %1: %2")
                     .arg(path, error));
        return false;
    }

    struct ExternalBackup {
        QString path;
        QByteArray data;
        bool existed = false;
    };
    ExternalBackup spawnBackup;
    ExternalBackup houseBackup;
    ExternalBackup npcBackup;
    ExternalBackup zoneBackup;

    auto captureBackup = [this](const QString &target, ExternalBackup &backup,
                                const QString &label) {
        if (target.isEmpty()) return true;
        backup.path = target;
        backup.existed = QFileInfo::exists(target);
        if (!backup.existed) return true;
        QFile original(target);
        if (!original.open(QIODevice::ReadOnly)) {
            setError(QStringLiteral("Cannot back up the existing file %1: %2")
                         .arg(label, target));
            return false;
        }
        backup.data = original.readAll();
        if (original.error() != QFileDevice::NoError) {
            setError(QStringLiteral("Failed to read the existing file %1: %2")
                         .arg(label, target));
            return false;
        }
        return true;
    };

    if (!captureBackup(spawnTarget, spawnBackup, QStringLiteral("spawn file"))
        || !captureBackup(houseTarget, houseBackup, QStringLiteral("house file"))
        || !captureBackup(npcTarget, npcBackup, QStringLiteral("NPC file"))
        || !captureBackup(zoneTarget, zoneBackup, QStringLiteral("zone file"))) {
        const QString error = m_errorString;
        restoreDocumentMetadata();
        setError(error);
        return false;
    }

    QSaveFile spawnOutput(spawnTarget);
    QSaveFile houseOutput(houseTarget);
    QSaveFile npcOutput(npcTarget);
    QSaveFile zoneOutput(zoneTarget);
    auto stage = [this](QSaveFile &output, const QString &target,
                        const QByteArray &data, const QString &label) {
        if (target.isEmpty()) return true;
        if (!output.open(QIODevice::WriteOnly | QIODevice::Truncate)
            || output.write(data) != data.size()) {
            setError(QStringLiteral("Cannot prepare file %1: %2")
                         .arg(label, target));
            return false;
        }
        return true;
    };

    if (!stage(spawnOutput, spawnTarget, spawnData, QStringLiteral("spawn file"))
        || !stage(houseOutput, houseTarget, houseData, QStringLiteral("house file"))
        || !stage(npcOutput, npcTarget, npcData, QStringLiteral("NPC file"))
        || !stage(zoneOutput, zoneTarget, zoneData, QStringLiteral("zone file"))) {
        const QString error = m_errorString;
        restoreDocumentMetadata();
        setError(error);
        return false;
    }

    auto createPersistentBackup = [this](const QString &target,
                                         const QString &label) {
        if (target.isEmpty() || !QFileInfo::exists(target)) return true;

        QFile input(target);
        QSaveFile output(target + QStringLiteral(".bak"));
        if (!input.open(QIODevice::ReadOnly)
            || !output.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            setError(QStringLiteral("Cannot create %1 backup: %2.bak")
                         .arg(label, target));
            return false;
        }
        QByteArray buffer(1024 * 1024, Qt::Uninitialized);
        while (true) {
            const qint64 count = input.read(buffer.data(), buffer.size());
            if (count < 0 || (count > 0 && output.write(buffer.constData(), count) != count)) {
                output.cancelWriting();
                setError(QStringLiteral("Failed while writing %1 backup: %2.bak")
                             .arg(label, target));
                return false;
            }
            if (count == 0) break;
        }
        if (!output.commit()) {
            setError(QStringLiteral("Cannot commit %1 backup: %2.bak")
                         .arg(label, target));
            return false;
        }
        return true;
    };

    if (!recoveryMode
        && (!createPersistentBackup(path, QStringLiteral("map"))
            || !createPersistentBackup(spawnTarget, QStringLiteral("spawn file"))
            || !createPersistentBackup(houseTarget, QStringLiteral("house file"))
            || !createPersistentBackup(npcTarget, QStringLiteral("NPC file"))
            || !createPersistentBackup(zoneTarget, QStringLiteral("zone file")))) {
        const QString error = m_errorString;
        restoreDocumentMetadata();
        setError(error);
        return false;
    }

    auto restoreBackup = [](const ExternalBackup &backup) {
        if (backup.path.isEmpty()) return true;
        if (!backup.existed)
            return !QFileInfo::exists(backup.path) || QFile::remove(backup.path);
        QSaveFile output(backup.path);
        return output.open(QIODevice::WriteOnly | QIODevice::Truncate)
            && output.write(backup.data) == backup.data.size()
            && output.commit();
    };
    std::vector<const ExternalBackup *> committed;
    auto rollback = [&](const QString &originalError) {
        bool restored = true;
        for (auto it = committed.rbegin(); it != committed.rend(); ++it)
            restored = restoreBackup(**it) && restored;
        restoreDocumentMetadata();
        setError(restored
            ? originalError
            : originalError + QStringLiteral("; warning: not all XML files could be restored"));
        return false;
    };
    struct Pending { QSaveFile *output; const QString *target; const ExternalBackup *backup; const char *label; };
    const Pending pending[] = {
        {&spawnOutput, &spawnTarget, &spawnBackup, "spawn"},
        {&npcOutput, &npcTarget, &npcBackup, "NPC"},
        {&houseOutput, &houseTarget, &houseBackup, "house"},
        {&zoneOutput, &zoneTarget, &zoneBackup, "zone"},
    };
    for (const Pending &entry : pending) {
        if (entry.target->isEmpty()) continue;
        if (!entry.output->commit())
            return rollback(QStringLiteral("Failed to commit %1 file: %2")
                                .arg(QLatin1String(entry.label), *entry.target));
        committed.push_back(entry.backup);
    }
    if (!mapOutput.commit())
        return rollback(QStringLiteral("Failed to commit map file: %1").arg(path));

    if (!recoveryMode && (!spawnTarget.isEmpty() || m_spawnFile.isEmpty())) {
        m_spawnsXmlLoaded = true;
        m_spawnsModified = false;
    }
    if (!recoveryMode && (!houseTarget.isEmpty() || m_houseFile.isEmpty())) {
        m_housesXmlLoaded = true;
        m_housesModified = false;
    }
    if (!recoveryMode && canary) {
        if (!npcTarget.isEmpty() || m_canary.npcFile.isEmpty()) {
            m_canary.npcXmlLoaded = true;
            m_canary.npcModified = false;
        }
    }

    if (!recoveryMode && m_filePath != path) {
        m_filePath = path;
        emit filePathChanged();
    }
    if (!recoveryMode) setDirty(false);
    return true;
}

int OtbmReader::suggestedClientVersion() const
{
    if (!m_loaded) return 0;
    if (isCanaryFormat()) return kCanaryClientVersion;
    return clientVersionForItemsMinor(m_otbItemsMinor);
}

int OtbmReader::clientVersionForItemsMinor(quint32 minor)
{

    static const int table[] = {
        0,    740,  755,  772,  780,  790,  792,  800,  810,  811,
        820,  830,  840,  841,  842,  850,  854,  854,  855,  860,
        860,  861,  862,  870,  871,  872,  873,  900,  910,  920,
        940,  944,  944,  944,  944,  946,  950,  952,  953,  954,
        960,  961,  963,  970,  980,  981,  982,  983,  985,  986,
        1010, 1020, 1021, 1030, 1031, 1041, 1077, 1098, 10100
    };
    const int id = static_cast<int>(minor);
    if (id >= 1 && id < static_cast<int>(sizeof(table) / sizeof(table[0])))
        return table[id];

    return id > 0 ? 1098 : 0;
}

QVariantList OtbmReader::townsList() const
{
    QVariantList out;
    for (const OtbmTown &t : m_towns) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), static_cast<int>(t.id));
        m.insert(QStringLiteral("name"), t.name);
        m.insert(QStringLiteral("x"), static_cast<int>(t.temple_x));
        m.insert(QStringLiteral("y"), static_cast<int>(t.temple_y));
        m.insert(QStringLiteral("z"), static_cast<int>(t.temple_z));
        out.append(m);
    }
    return out;
}

QVariantList OtbmReader::waypointsList() const
{
    QVariantList out;
    for (int index = 0; index < static_cast<int>(m_waypoints.size()); ++index) {
        const OtbmWaypoint &wp = m_waypoints[static_cast<size_t>(index)];
        QVariantMap m;
        m.insert(QStringLiteral("index"), index);
        m.insert(QStringLiteral("name"), wp.name);
        m.insert(QStringLiteral("x"), static_cast<int>(wp.x));
        m.insert(QStringLiteral("y"), static_cast<int>(wp.y));
        m.insert(QStringLiteral("z"), static_cast<int>(wp.z));
        out.append(m);
    }
    return out;
}

int OtbmReader::addWaypoint()
{
    QSet<QString> names;
    for (const OtbmWaypoint &waypoint : m_waypoints) names.insert(waypoint.name);
    QString name = QStringLiteral("New Waypoint");
    int suffix = 2;
    while (names.contains(name))
        name = QStringLiteral("New Waypoint (%1)").arg(suffix++);

    OtbmWaypoint waypoint;
    waypoint.name = name;
    m_waypoints.push_back(std::move(waypoint));
    emit mapChanged();
    return static_cast<int>(m_waypoints.size()) - 1;
}

void OtbmReader::removeWaypoint(int index)
{
    if (index < 0 || index >= static_cast<int>(m_waypoints.size())) return;
    m_waypoints.erase(m_waypoints.begin() + index);
    emit mapChanged();
}

void OtbmReader::renameWaypoint(int index, const QString &name)
{
    const QString trimmed = name.trimmed();
    if (index < 0 || index >= static_cast<int>(m_waypoints.size())
        || trimmed.isEmpty()) return;
    for (int i = 0; i < static_cast<int>(m_waypoints.size()); ++i)
        if (i != index && m_waypoints[static_cast<size_t>(i)].name == trimmed)
            return;
    OtbmWaypoint &waypoint = m_waypoints[static_cast<size_t>(index)];
    if (waypoint.name == trimmed) return;
    waypoint.name = trimmed;
    emit mapChanged();
}

void OtbmReader::setWaypointPosition(int index, int x, int y, int z)
{
    if (index < 0 || index >= static_cast<int>(m_waypoints.size())
        || x < 0 || x > 65535 || y < 0 || y > 65535 || z < 0 || z > 15) return;
    OtbmWaypoint &waypoint = m_waypoints[static_cast<size_t>(index)];
    if (waypoint.x == x && waypoint.y == y && waypoint.z == z) return;
    waypoint.x = static_cast<uint16_t>(x);
    waypoint.y = static_cast<uint16_t>(y);
    waypoint.z = static_cast<uint8_t>(z);
    emit mapChanged();
}

int OtbmReader::addTown()
{
    uint32_t maxId = 0;
    for (const OtbmTown &t : m_towns) maxId = std::max(maxId, t.id);
    OtbmTown town;
    town.id = maxId + 1;
    town.name = QStringLiteral("New Town");
    m_towns.push_back(town);
    emit mapChanged();
    return static_cast<int>(town.id);
}

void OtbmReader::removeTown(int id)
{
    auto it = std::find_if(m_towns.begin(), m_towns.end(),
                            [id](const OtbmTown &t) { return static_cast<int>(t.id) == id; });
    if (it == m_towns.end()) return;
    m_towns.erase(it);
    emit mapChanged();
}

void OtbmReader::renameTown(int id, const QString &name)
{
    for (OtbmTown &t : m_towns) {
        if (static_cast<int>(t.id) == id) {
            t.name = name;
            emit mapChanged();
            return;
        }
    }
}

void OtbmReader::setTownTemple(int id, int x, int y, int z)
{
    if (x < 0 || x > 65535 || y < 0 || y > 65535 || z < 0 || z > 15) return;
    for (OtbmTown &t : m_towns) {
        if (static_cast<int>(t.id) == id) {
            t.temple_x = static_cast<uint16_t>(x);
            t.temple_y = static_cast<uint16_t>(y);
            t.temple_z = static_cast<uint8_t>(z);
            emit mapChanged();
            return;
        }
    }
}

QVariantMap OtbmReader::header() const
{
    QVariantMap map;
    map.insert(QStringLiteral("loaded"), m_loaded);
    map.insert(QStringLiteral("otbmVersion"), static_cast<int>(m_otbmVersion));
    map.insert(QStringLiteral("width"), m_width);
    map.insert(QStringLiteral("height"), m_height);
    map.insert(QStringLiteral("otbItemsMajorVersion"), static_cast<int>(m_otbItemsMajor));
    map.insert(QStringLiteral("otbItemsMinorVersion"), static_cast<int>(m_otbItemsMinor));
    map.insert(QStringLiteral("description"), m_description);
    map.insert(QStringLiteral("spawnFile"), m_spawnFile);
    map.insert(QStringLiteral("houseFile"), m_houseFile);
    map.insert(QStringLiteral("tileCount"), tileCount());
    map.insert(QStringLiteral("itemCount"), m_itemCount);
    map.insert(QStringLiteral("townCount"), townCount());
    map.insert(QStringLiteral("waypointCount"), waypointCount());
    return map;
}

QVariantList OtbmReader::tilesOnFloor(int z) const
{
    QVariantList result;
    for (const OtbmTile &tile : m_tiles) {
        if (tile.z != z) {
            continue;
        }
        QVariantMap tileMap;
        tileMap.insert(QStringLiteral("x"), tile.x);
        tileMap.insert(QStringLiteral("y"), tile.y);
        tileMap.insert(QStringLiteral("z"), tile.z);
        tileMap.insert(QStringLiteral("flags"), static_cast<int>(tile.flags));
        tileMap.insert(QStringLiteral("isHouse"), tile.is_house);
        if (tile.is_house) {
            tileMap.insert(QStringLiteral("houseId"), tile.house_id);
        }

        QVariantList items;
        for (const OtbmMapItem &item : tile.items) {
            items.append(itemToVariant(item));
        }
        tileMap.insert(QStringLiteral("items"), items);
        result.append(tileMap);
    }
    return result;
}

void OtbmReader::invalidateZoneIndex()
{
    m_zoneIndexDirty=true;m_zoneAreas.clear();++m_zoneRevision;
}
void OtbmReader::ensureZoneIndex() const
{
    if (!m_zoneIndexDirty) return;
    m_zoneGeometry.clear();
    m_zoneAreas.clear();
    // Uniting one cell at a time costs O(rectangles) per cell, which made the
    // rebuild quadratic on large ragged zones. Sorted row runs are merged
    // pairwise instead, so each level of the merge is linear.
    QHash<quint32, std::vector<quint32>> cellsByZoneFloor;
    for (const auto &tile : m_tiles)
        for (auto id : tile.zone_ids.values())
            cellsByZoneFloor[(quint32(id) << 4) | tile.z].push_back((quint32(tile.y) << 16) | tile.x);
    for (auto entry = cellsByZoneFloor.begin(); entry != cellsByZoneFloor.end(); ++entry) {
        auto &cells = entry.value();
        std::sort(cells.begin(), cells.end());
        cells.erase(std::unique(cells.begin(), cells.end()), cells.end());
        std::vector<QRegion> regions;
        for (size_t first = 0; first < cells.size();) {
            size_t last = first + 1;
            while (last < cells.size() && cells[last] == cells[last - 1] + 1
                && (cells[last] >> 16) == (cells[first] >> 16))
                ++last;
            regions.emplace_back(int(cells[first] & 0xFFFF), int(cells[first] >> 16), int(last - first), 1);
            first = last;
        }
        while (regions.size() > 1) {
            const size_t merged = (regions.size() + 1) / 2;
            for (size_t index = 0; index < merged; ++index) {
                const size_t left = index * 2;
                regions[index]
                    = left + 1 < regions.size() ? regions[left].united(regions[left + 1]) : regions[left];
            }
            regions.resize(merged);
        }
        m_zoneGeometry[int(entry.key() >> 4)][int(entry.key() & 0xF)] = regions.front();
    }
    m_zoneIndexDirty = false;
}
void OtbmReader::updateZoneIndex(int x,int y,int z,const TileZoneIds &before,const TileZoneIds &after)
{
    applyZoneIndexChange(x, y, z, before, after);
    if (!m_undoGrouping) emit zonesChanged();
}

void OtbmReader::applyZoneIndexChange(
    int x, int y, int z, const TileZoneIds &before, const TileZoneIds &after)
{
    if (before.values() == after.values()) return;
    if(!m_zoneIndexDirty){
        const QRegion cell(QRect(x,y,1,1));
        for(auto id:before.values())if(!after.contains(id)){m_zoneGeometry[id][z]-=cell;if(m_zoneGeometry[id][z].isEmpty())m_zoneGeometry[id].remove(z);if(m_zoneGeometry[id].isEmpty())m_zoneGeometry.remove(id);}
        for(auto id:after.values())if(!before.contains(id))m_zoneGeometry[id][z]|=cell;
    }
    for(auto id:before.values())m_zoneAreas.remove(id);for(auto id:after.values())m_zoneAreas.remove(id);
    ++m_zoneRevision;
}
QRegion OtbmReader::zoneGeometry(int id,int floor) const {ensureZoneIndex();return m_zoneGeometry.value(id).value(floor);}
QVariantList OtbmReader::zoneIds() const
{
    ensureZoneIndex();QVariantList ids;for(auto it=m_zoneGeometry.cbegin();it!=m_zoneGeometry.cend();++it)if(!it.value().isEmpty())ids.append(it.key());return ids;
}
int OtbmReader::nextZoneId() const
{
    ensureZoneIndex();
    for (int id = 1; id <= 65535; ++id)
        if (!m_reservedZoneIds.contains(id) && !m_zoneNames.contains(id) && !m_zoneGeometry.contains(id))
            return id;
    return 0;
}

QVariantList OtbmReader::zoneAreas(int id) const
{
    if (m_undoGrouping) return m_zoneAreas.value(id);
    ensureZoneIndex();
    const auto cached = m_zoneAreas.constFind(id);
    if (cached != m_zoneAreas.cend()) return cached.value();
    const auto floors = m_zoneGeometry.constFind(id);
    if (floors == m_zoneGeometry.cend()) return {};
    const auto areas = connectedZoneAreas(floors.value());
    m_zoneAreas.insert(id, areas);
    return areas;
}

QVariantList OtbmReader::connectedZoneAreas(const QMap<int, QRegion> &floors)
{
    QVariantList result;
    for(auto f=floors.cbegin();f!=floors.cend();++f){
        std::vector<QRect> rects;for(const auto &rect:f.value())rects.push_back(rect);
        std::vector<int> parent(rects.size());for(size_t i=0;i<parent.size();++i)parent[i]=int(i);
        auto root=[&](int i){while(parent[size_t(i)]!=i){parent[size_t(i)]=parent[size_t(parent[size_t(i)])];i=parent[size_t(i)];}return i;};
        for(size_t i=0;i<rects.size();++i)for(size_t j=i+1;j<rects.size() && rects[j].top()<=rects[i].bottom()+1;++j)
            if(rects[i].adjusted(-1,-1,1,1).intersects(rects[j]))parent[size_t(root(int(j)))]=root(int(i));
        QMap<int,QVariantMap> groups;
        for(size_t i=0;i<rects.size();++i){const auto &r=rects[i];auto &g=groups[root(int(i))];
            if(g.isEmpty())g={{"floor",f.key()},{"x",r.center().x()},{"y",r.center().y()},{"tiles",qint64(0)}};
            g["tiles"]=g.value("tiles").toLongLong()+qint64(r.width())*r.height();}
        for(const auto &g:groups)result.append(g);
    }
    std::sort(result.begin(),result.end(),[](const QVariant &a,const QVariant &b){const auto x=a.toMap(),y=b.toMap();if(x.value("tiles")!=y.value("tiles"))return x.value("tiles").toLongLong()>y.value("tiles").toLongLong();if(x.value("floor")!=y.value("floor"))return x.value("floor").toInt()<y.value("floor").toInt();if(x.value("y")!=y.value("y"))return x.value("y").toInt()<y.value("y").toInt();return x.value("x").toInt()<y.value("x").toInt();});
    return result;
}
