#include "tilesetstore.h"

#include "profilefile.h"
#include "otbreader.h"

#include "dmedatadir.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QCoreApplication>
#include <QSaveFile>

#include <algorithm>
#include <iterator>

TilesetStore::TilesetStore(QObject *parent)
    : QObject(parent)
{
}

void TilesetStore::clear()
{
    m_path.clear();
    m_names.clear();
    m_items.clear();
    m_collectionMonsters.clear();
    bump();
}

namespace {
int entryServerId(const QVariant &entry)
{
    return entry.metaType().id() == QMetaType::QVariantMap
        ? entry.toMap().value(QStringLiteral("id")).toInt() : entry.toInt();
}

constexpr const char *kCategories[] = {
    "terrain", "doodad", "item", "raw", "collection", "door"
};
const QString kCollection = QStringLiteral("collection");
const QString kCollectionMonsters = QStringLiteral("collectionMonsters");
}

bool TilesetStore::loadJson()
{
    QFile f(m_path);
    if (!f.exists()) return false;
    if (!f.open(QIODevice::ReadOnly)) {
        m_unreadableFileError = ProfileFile::unreadableError(m_path, f.errorString());
        return false;
    }

    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &error);
    if (!doc.isObject()) {
        m_unreadableFileError = ProfileFile::unreadableError(m_path, error.errorString());
        return false;
    }
    const QJsonObject root = doc.object();

    bool any = false;
    for (const char *catC : kCategories) {
        const QString cat = QString::fromLatin1(catC);
        if (!root.contains(cat) || !root.value(cat).isObject()) continue;
        const QJsonObject catObj = root.value(cat).toObject();
        for (auto it = catObj.begin(); it != catObj.end(); ++it) {
            if (!it.value().isArray()) continue;
            QVariantList ids;
            for (const QJsonValue &v : it.value().toArray()) {
                const QVariant entry = v.isObject() ? QVariant(v.toObject().toVariantMap()) : QVariant(v.toInt());
                if (entryServerId(entry) > 0) ids.append(entry);
            }
            m_names[cat].append(it.key());
            m_items[cat][it.key()] = ids;
            any = true;
        }
    }
    const QJsonObject collections = root.value(kCollectionMonsters).toObject();
    for (const QString &name : m_names.value(kCollection)) {
        QStringList monsters;
        for (const QJsonValue &value : collections.value(name).toArray()) {
            const QString monster = value.toString();
            if (!monster.isEmpty() && !monsters.contains(monster, Qt::CaseInsensitive))
                monsters.append(monster);
        }
        if (!monsters.isEmpty())
            m_collectionMonsters.insert(name, monsters);
    }
    return any;
}

void TilesetStore::setErrorString(const QString &message)
{
    if (m_errorString == message) return;
    m_errorString = message;
    emit errorStringChanged();
}

bool TilesetStore::saveJson()
{
    if (m_path.isEmpty()) {
        setErrorString(QStringLiteral("No data profile was selected for tilesets."));
        return false;
    }
    if (!m_unreadableFileError.isEmpty()) {
        setErrorString(m_unreadableFileError);
        return false;
    }

    QJsonObject root;
    for (const char *catC : kCategories) {
        const QString cat = QString::fromLatin1(catC);
        const auto namesIt = m_names.find(cat);
        if (namesIt == m_names.end() || namesIt->isEmpty()) continue;
        QJsonObject catObj;
        const auto &itemsForCat = m_items.value(cat);
        for (const QString &name : *namesIt) {
            catObj.insert(name, QJsonArray::fromVariantList(itemsForCat.value(name)));
        }
        root.insert(cat, catObj);
    }
    if (!m_collectionMonsters.isEmpty()) {
        QJsonObject collections;
        for (auto it = m_collectionMonsters.cbegin(); it != m_collectionMonsters.cend(); ++it)
            collections.insert(it.key(), QJsonArray::fromStringList(it.value()));
        root.insert(kCollectionMonsters, collections);
    }

    const QString dir = QFileInfo(m_path).absolutePath();
    if (!QDir().mkpath(dir)) {
        setErrorString(QStringLiteral("Cannot create directory: %1").arg(dir));
        return false;
    }

    const QByteArray json = QJsonDocument(root).toJson(QJsonDocument::Indented);
    QSaveFile f(m_path);
    if (!f.open(QIODevice::WriteOnly)) {
        setErrorString(QStringLiteral("Cannot open %1: %2").arg(m_path, f.errorString()));
        return false;
    }
    if (f.write(json) != json.size()) {
        setErrorString(QStringLiteral("Cannot write %1: %2").arg(m_path, f.errorString()));
        f.cancelWriting();
        return false;
    }
    if (!f.commit()) {
        setErrorString(QStringLiteral("Cannot commit %1: %2").arg(m_path, f.errorString()));
        return false;
    }
    setErrorString(QString());
    return true;
}

bool TilesetStore::loadForVersion(int clientVersion)
{
    return loadForDir(QString::number(clientVersion));
}

bool TilesetStore::loadForDir(const QString &dirName)
{
    clear();
    m_path = QDir(dmeDataDir()).filePath(QStringLiteral("%1/tilesets.json").arg(dirName));
    m_unreadableFileError.clear();
    const bool has = loadJson();
    bump();
    return has;
}

QStringList TilesetStore::namesFor(const QString &category) const
{
    auto names = m_names.value(category);
    if (category == QLatin1String("raw")) {
        names.removeAll(QStringLiteral("Others"));
        if (m_itemSource || !m_rawOthers.isEmpty()) names.append(QStringLiteral("Others"));
    }
    return names;
}

QVariantList TilesetStore::entriesFor(const QString &category, const QString &name) const
{
    if (category == QLatin1String("raw") && name == QLatin1String("Others")) return m_rawOthers;
    return m_items.value(category).value(name);
}

QVariantList TilesetStore::itemsFor(const QString &category, const QString &name) const
{
    if (category == QLatin1String("raw") && name == QLatin1String("Others")) return m_rawOthers;
    const auto entries = entriesFor(category, name);
    QVariantList ids;
    QSet<int> seen;
    ids.reserve(entries.size());
    for (const QVariant &entry : entries) {
        const int id = entryServerId(entry);
        if (!seen.contains(id)) {
            ids.append(id);
            seen.insert(id);
        }
    }
    return ids;
}

QString TilesetStore::tilesetForItem(const QString &category, int serverId) const
{
    const QStringList names = m_names.value(category);
    const auto categoryItems = m_items.constFind(category);
    if (categoryItems == m_items.cend()) return category == QLatin1String("raw") && m_rawOtherIds.contains(serverId) ? QStringLiteral("Others") : QString();

    for (const QString &name : names) {
        if (category == QLatin1String("raw") && name == QLatin1String("Others")) continue;
        const QVariantList items = categoryItems->value(name);
        for (const QVariant &item : items)
            if (entryServerId(item) == serverId) return name;
    }
    return category == QLatin1String("raw") && m_rawOtherIds.contains(serverId) ? QStringLiteral("Others") : QString();
}

bool TilesetStore::isCustomOnly(const QString &category, const QString &name) const
{
    return !(category == QLatin1String("raw") && name == QLatin1String("Others")) && m_names.value(category).contains(name);
}

bool TilesetStore::newTileset(const QString &category, const QString &name,
                             const QVariantList &serverIds)
{
    return createTileset(category, name, serverIds, {});
}

bool TilesetStore::createTileset(const QString &category, const QString &name,
                                 const QVariantList &serverIds, const QString &monster)
{
    if (category == QLatin1String("raw") && name.trimmed() == QLatin1String("Others")) {
        setErrorString(QStringLiteral("RAW Others is managed automatically. Choose a named RAW tileset."));
        return false;
    }
    const QString cleanName = name.trimmed();
    if (cleanName.isEmpty()) {
        setErrorString(QStringLiteral("Enter a name."));
        return false;
    }
    if (m_names.value(category).contains(cleanName)) {
        setErrorString(QStringLiteral("A tileset named '%1' already exists.").arg(cleanName));
        return false;
    }
    const auto oldNames = m_names;
    const auto oldItems = m_items;
    m_names[category].append(cleanName);
    QVariantList ids;
    QSet<int> seen;
    for (const QVariant &value : serverIds) {
        const int id = value.toInt();
        if (id <= 0 || seen.contains(id)) continue;
        ids.append(id);
        seen.insert(id);
    }
    m_items[category][cleanName] = ids;
    if (!monster.isEmpty())
        m_collectionMonsters.insert(cleanName, {monster});
    if (!saveJson()) {
        m_names = oldNames;
        m_items = oldItems;
        if (!monster.isEmpty())
            m_collectionMonsters.remove(cleanName);
        return false;
    }
    bump();
    return true;
}

bool TilesetStore::renameTileset(const QString &category, const QString &name,
                                 const QString &newName)
{
    if (category == QLatin1String("raw") && (name.trimmed() == QLatin1String("Others")
                                            || newName.trimmed() == QLatin1String("Others"))) {
        setErrorString(QStringLiteral("RAW Others is managed automatically. Choose a named RAW tileset."));
        return false;
    }
    const QString cleanName = name.trimmed();
    const QString cleanNewName = newName.trimmed();
    if (cleanName.isEmpty() || cleanNewName.isEmpty()) return false;
    QStringList &names = m_names[category];
    const int index = names.indexOf(cleanName);
    if (index < 0) return false;
    if (cleanName == cleanNewName) return true;
    if (names.contains(cleanNewName)) {
        setErrorString(QStringLiteral("A tileset named '%1' already exists.").arg(cleanNewName));
        return false;
    }

    const auto oldNames = m_names;
    const auto oldItems = m_items;
    const auto oldMonsters = m_collectionMonsters;
    names[index] = cleanNewName;
    m_items[category].insert(cleanNewName, m_items[category].take(cleanName));
    if (category == kCollection && m_collectionMonsters.contains(cleanName))
        m_collectionMonsters.insert(cleanNewName, m_collectionMonsters.take(cleanName));
    if (!saveJson()) {
        m_names = oldNames;
        m_items = oldItems;
        m_collectionMonsters = oldMonsters;
        return false;
    }
    bump();
    return true;
}

bool TilesetStore::deleteTileset(const QString &category, const QString &name)
{
    if (category == QLatin1String("raw") && name.trimmed() == QLatin1String("Others")) {
        setErrorString(QStringLiteral("RAW Others is managed automatically. Choose a named RAW tileset."));
        return false;
    }
    if (!m_names.value(category).contains(name)) return false;
    const auto oldNames = m_names;
    const auto oldItems = m_items;
    const auto oldMonsters = m_collectionMonsters;
    m_names[category].removeAll(name);
    m_items[category].remove(name);
    if (category == kCollection)
        m_collectionMonsters.remove(name);
    if (!saveJson()) {
        m_names = oldNames;
        m_items = oldItems;
        m_collectionMonsters = oldMonsters;
        return false;
    }
    bump();
    return true;
}

bool TilesetStore::addItem(const QString &category, const QString &name, int serverId)
{
    if (category == QLatin1String("raw") && name.trimmed() == QLatin1String("Others")) {
        setErrorString(QStringLiteral("RAW Others is managed automatically. Choose a named RAW tileset."));
        return false;
    }
    if (name.isEmpty()) return false;
    const auto oldNames = m_names;
    const auto oldItems = m_items;
    if (!m_names.value(category).contains(name)) m_names[category].append(name);
    QVariantList &list = m_items[category][name];
    if (list.contains(serverId)) return true;
    list.append(serverId);
    if (!saveJson()) {
        m_names = oldNames;
        m_items = oldItems;
        return false;
    }
    bump();
    return true;
}

bool TilesetStore::addItems(const QString &category, const QString &name,
                            const QVariantList &serverIds)
{
    if (category == QLatin1String("raw") && name.trimmed() == QLatin1String("Others")) {
        setErrorString(QStringLiteral("RAW Others is managed automatically. Choose a named RAW tileset."));
        return false;
    }
    if (name.isEmpty() || serverIds.isEmpty()) return false;
    const auto oldNames = m_names;
    const auto oldItems = m_items;
    if (!m_names.value(category).contains(name)) m_names[category].append(name);
    QVariantList &list = m_items[category][name];
    bool changed = false;
    for (const QVariant &value : serverIds) {
        const int serverId = value.toInt();
        if (serverId <= 0 || list.contains(serverId)) continue;
        list.append(serverId);
        changed = true;
    }
    if (!changed) return true;
    if (!saveJson()) {
        m_names = oldNames;
        m_items = oldItems;
        return false;
    }
    bump();
    return true;
}

bool TilesetStore::removeItem(const QString &category, const QString &name, int serverId)
{
    if (category == QLatin1String("raw") && name.trimmed() == QLatin1String("Others")) {
        setErrorString(QStringLiteral("RAW Others is managed automatically. Choose a named RAW tileset."));
        return false;
    }
    if (!itemsFor(category, name).contains(serverId)) return false;
    const auto oldNames = m_names;
    const auto oldItems = m_items;
    QVariantList &list = m_items[category][name];
    list.removeIf([serverId](const QVariant &entry) { return entryServerId(entry) == serverId; });
    if (!saveJson()) {
        m_names = oldNames;
        m_items = oldItems;
        return false;
    }
    bump();
    return true;
}

QStringList TilesetStore::monstersFor(const QString &name) const
{
    return m_collectionMonsters.value(name);
}

bool TilesetStore::newMonsterCollection(const QString &name, const QString &monster)
{
    if (monster.trimmed().isEmpty()) {
        setErrorString(QStringLiteral("Choose a monster to add."));
        return false;
    }
    return createTileset(kCollection, name, {}, monster);
}

bool TilesetStore::addMonsterToCollection(const QString &name, const QString &monster)
{
    if (!m_names.value(kCollection).contains(name) || monster.trimmed().isEmpty()) {
        setErrorString(QStringLiteral("Choose an existing collection and a monster to add."));
        return false;
    }
    QStringList monsters = monstersFor(name);
    if (monsters.contains(monster, Qt::CaseInsensitive))
        return true;
    monsters.append(monster);
    return saveMonsters(name, monsters);
}

bool TilesetStore::removeMonsterFromCollection(const QString &name, const QString &monster)
{
    QStringList monsters = monstersFor(name);
    const auto match = std::find_if(monsters.cbegin(), monsters.cend(), [&monster](const QString &entry) {
        return entry.compare(monster, Qt::CaseInsensitive) == 0;
    });
    if (match == monsters.cend()) {
        setErrorString(QStringLiteral("This monster is no longer in the collection."));
        return false;
    }
    monsters.removeAt(std::distance(monsters.cbegin(), match));
    return saveMonsters(name, monsters);
}

bool TilesetStore::saveMonsters(const QString &name, const QStringList &monsters)
{
    const auto oldMonsters = m_collectionMonsters;
    if (monsters.isEmpty())
        m_collectionMonsters.remove(name);
    else
        m_collectionMonsters.insert(name, monsters);
    if (!saveJson()) {
        m_collectionMonsters = oldMonsters;
        return false;
    }
    bump();
    return true;
}

void TilesetStore::setItemSource(OtbReader *source)
{
    if (source == m_itemSource) return;
    if (m_itemSource) disconnect(m_itemSource, nullptr, this, nullptr);
    m_itemSource = source;
    if (source) {
        connect(source, &QAbstractItemModel::modelReset, this, &TilesetStore::bump);
        connect(source, &OtbReader::loadedChanged, this, &TilesetStore::bump);
    }
    bump();
}

void TilesetStore::bump()
{
    if (m_preparedPublication) return;
    rebuildRawOthers();
    ++m_revision;
    emit tilesetsChanged();
}

void TilesetStore::rebuildRawOthers()
{
    m_rawOthers.clear(); m_rawOtherIds.clear();
    if (m_itemSource) {
        // Others is the complete RAW catalogue, including categorized items.
        for (int row = 0; row < m_itemSource->rowCount(); ++row) {
            const int id = m_itemSource->data(m_itemSource->index(row, 0), OtbReader::ServerIdRole).toInt();
            if (id > 0) {
                m_rawOthers.append(id); m_rawOtherIds.insert(id);
            }
        }
    } else {
        const auto raw = m_items.value(QStringLiteral("raw"));
        for (const auto &value : raw.value(QStringLiteral("Others"))) {
            const int id = entryServerId(value);
            if (id > 0 && !m_rawOtherIds.contains(id)) {
                m_rawOthers.append(id); m_rawOtherIds.insert(id);
            }
        }
    }
}
