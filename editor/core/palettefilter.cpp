#include "palettefilter.h"
#include "otbreader.h"
#include "brushstore.h"
#include "sprreader.h"

#include <QRegularExpression>

#include <utility>
#include <limits>

PaletteFilter::PaletteFilter(QObject *parent)
    : QAbstractListModel(parent)
{
}

void PaletteFilter::setSourceModel(QAbstractItemModel *model)
{
    if (model == m_sourceModel) return;
    if (m_sourceModel) disconnect(m_sourceModel, nullptr, this, nullptr);
    m_sourceModel = model;
    if (model) {
        connect(model, &QAbstractItemModel::modelReset, this, &PaletteFilter::rebuild);
        connect(model, &QAbstractItemModel::dataChanged, this, &PaletteFilter::rebuild);
        connect(model, &QAbstractItemModel::rowsInserted, this, &PaletteFilter::rebuild);
        connect(model, &QAbstractItemModel::rowsRemoved, this, &PaletteFilter::rebuild);
        connect(model, &QAbstractItemModel::rowsMoved, this, &PaletteFilter::rebuild);
        connect(model, &QAbstractItemModel::layoutChanged, this, &PaletteFilter::rebuild);
        connect(model, &QObject::destroyed, this, [this] {
            rebuild();
            emit sourceModelChanged();
        });
    }
    rebuild();
    emit sourceModelChanged();
}

int PaletteFilter::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant PaletteFilter::data(const QModelIndex &index, int role) const
{
    if (!m_sourceModel || !index.isValid() || index.row() >= m_rows.size()) return {};
    const auto &row = m_rows.at(index.row());
    if (role == BrushNameRole) return row.brush;
    if (role == BrushKindRole) return row.kind;
    return m_sourceModel->index(row.sourceRow, 0).data(role);
}

QHash<int, QByteArray> PaletteFilter::roleNames() const
{
    auto names = m_sourceModel ? m_sourceModel->roleNames() : QHash<int, QByteArray>{};
    names.insert(BrushNameRole, "paletteBrushName");
    names.insert(BrushKindRole, "paletteBrushKind");
    return names;
}

void PaletteFilter::setMode(const QString &m)
{
    if (m_mode == m) return;
    m_mode = m;
    if (m_mode != QLatin1String("ids")) {
        m_orderedEntries.clear();
        m_ordered = false;
    }
    rebuild();
    emit modeChanged();
}

void PaletteFilter::setSearchText(const QString &t)
{
    if (m_search == t) return;
    m_search = t;
    m_searchRangeFrom = -1;
    m_searchRangeTo = -1;
    static const QRegularExpression rangePattern(QStringLiteral("^\\s*([0-9]+)\\s*([+-])\\s*([0-9]+)\\s*$"));
    const auto rangeMatch = rangePattern.match(t);
    if (rangeMatch.hasMatch()) {
        bool fromOk = false;
        bool toOk = false;
        const int from = rangeMatch.captured(1).toInt(&fromOk);
        const int value = rangeMatch.captured(3).toInt(&toOk);
        const bool isOffset = rangeMatch.captured(2) == QLatin1String("+");
        if (fromOk && toOk && (!isOffset || value <= std::numeric_limits<int>::max() - from)) {
            const int to = isOffset ? from + value : value;
            m_searchRangeFrom = qMin(from, to);
            m_searchRangeTo = qMax(from, to);
        }
    }
    rebuild();
    emit searchTextChanged();
}

void PaletteFilter::setIds(const QVariantList &ids)
{
    QSet<int> newIds;
    newIds.reserve(ids.size());
    for (const QVariant &value : ids) newIds.insert(value.toInt());
    const bool modeChanged = m_mode != QLatin1String("ids");
    if (!modeChanged && !m_ordered && m_ids == newIds) return;
    m_ids = std::move(newIds);
    m_orderedEntries.clear();
    m_ordered = false;
    m_mode = QStringLiteral("ids");
    rebuild();
    if (modeChanged) emit this->modeChanged();
}

void PaletteFilter::setOrderedIds(const QVariantList &entries)
{
    const bool modeChanged = m_mode != QLatin1String("ids");
    if (!modeChanged && m_ordered && m_orderedEntries == entries) return;
    m_mode = QStringLiteral("ids");
    m_orderedEntries = entries;
    m_ordered = true;
    rebuild();
    if (modeChanged) emit this->modeChanged();
}

int PaletteFilter::rowForServerId(int serverId, const QString &brush) const
{
    if (brush.isEmpty()) return m_firstRowsById.value(serverId, -1);
    const int row = m_rowsByBrush.value(brush, -1);
    return serverIdAtRow(row) == serverId ? row : -1;
}

void PaletteFilter::setBrushStore(BrushStore *store)
{
    if (m_brushStore == store) return;
    if (m_brushStore) disconnect(m_brushStore, nullptr, this, nullptr);
    m_brushStore = store;
    if (m_brushStore) {
        connect(m_brushStore, &BrushStore::brushesChanged, this, &PaletteFilter::rebuild);
    }
    rebuild();
    emit brushStoreChanged();
}

int PaletteFilter::serverIdAtRow(int row) const
{
    if (row < 0 || row >= rowCount()) return 0;
    return index(row, 0).data(OtbReader::ServerIdRole).toInt();
}

void PaletteFilter::setSprReader(SprReader *reader)
{
    if (m_sprReader == reader) return;
    if (m_sprReader) disconnect(m_sprReader, nullptr, this, nullptr);
    m_sprReader = reader;
    if (m_sprReader) {
        connect(m_sprReader, &SprReader::itemImagesChanged, this, &PaletteFilter::rebuild);
    }
    rebuild();
    emit sprReaderChanged();
}

void PaletteFilter::setHideInvisibleSprites(bool hide)
{
    if (m_hideInvisibleSprites == hide) return;
    m_hideInvisibleSprites = hide;
    rebuild();
    emit hideInvisibleSpritesChanged();
}

void PaletteFilter::setHideNamedItems(bool hide)
{
    if (m_hideNamedItems == hide) return;
    m_hideNamedItems = hide;
    rebuild();
    emit hideNamedItemsChanged();
}

void PaletteFilter::setUseDoodadPreviews(bool use)
{
    if (m_useDoodadPreviews == use) return;
    m_useDoodadPreviews = use;
    rebuild();
    emit useDoodadPreviewsChanged();
}

bool PaletteFilter::doodadHasVisibleSprite(const QString &name) const
{
    auto *otb = qobject_cast<OtbReader *>(sourceModel());
    if (!m_sprReader || !m_brushStore || !otb) return true;
    const auto tiles = m_brushStore->doodadPreviewTiles(name);
    for (const auto &tile : tiles) {
        for (int serverId : tile.items) {
            if (m_sprReader->itemHasVisibleSprite(otb->clientIdForServerId(serverId)))
                return true;
        }
    }
    return false;
}

bool PaletteFilter::itemHasVisibleSprite(int serverId) const
{
    auto *otb = qobject_cast<OtbReader *>(sourceModel());
    if (!m_sprReader || !otb) return true;
    if (m_useDoodadPreviews && m_brushStore) {
        const QString doodad = m_brushStore->doodadBrushForServerId(serverId);
        if (!doodad.isEmpty() && !m_brushStore->doodadPreviewTiles(doodad).isEmpty())
            return doodadHasVisibleSprite(doodad);
    }
    return m_sprReader->itemHasVisibleSprite(otb->clientIdForServerId(serverId));
}

bool PaletteFilter::acceptsRow(const QModelIndex &idx, const QString &brush, const QString &kind) const
{
    const QString name = brush.isEmpty() ? idx.data(OtbReader::NameRole).toString() : brush;
    if (m_hideNamedItems && !name.trimmed().isEmpty()) return false;

    if (m_searchRangeFrom >= 0) {
        const int sid = idx.data(OtbReader::ServerIdRole).toInt();
        if (sid < m_searchRangeFrom || sid > m_searchRangeTo)
            return false;
    } else if (!m_search.isEmpty()) {
        const QString sid = idx.data(OtbReader::ServerIdRole).toString();
        const QStringList aliases = m_brushStore && brush.isEmpty()
                ? m_brushStore->searchAliasesForServerId(sid.toInt()) : QStringList{};
        bool aliasMatches = false;
        for (const QString &alias : aliases) {
            if (alias.contains(m_search, Qt::CaseInsensitive)) {
                aliasMatches = true;
                break;
            }
        }
        if (!name.contains(m_search, Qt::CaseInsensitive)
                && !sid.startsWith(m_search) && !aliasMatches)
            return false;
    }
    if (!m_hideInvisibleSprites) return true;
    if (kind == QLatin1String("doodad")) return doodadHasVisibleSprite(brush);
    return itemHasVisibleSprite(idx.data(OtbReader::ServerIdRole).toInt());
}

void PaletteFilter::rebuild()
{
    beginResetModel();
    m_rows.clear();
    m_firstRowsById.clear();
    m_rowsByBrush.clear();
    if (m_sourceModel && m_ordered) {
        const auto *otb = qobject_cast<const OtbReader *>(m_sourceModel.data());
        QHash<int, int> rowsById;
        if (!otb) {
            for (int row = 0; row < m_sourceModel->rowCount(); ++row)
                rowsById.insert(m_sourceModel->index(row, 0).data(OtbReader::ServerIdRole).toInt(), row);
        }

        m_rows.reserve(m_orderedEntries.size());
        QSet<int> seenRawIds;
        for (const QVariant &entry : std::as_const(m_orderedEntries)) {
            const auto named = entry.toMap();
            const int id = named.isEmpty() ? entry.toInt() : named.value(QStringLiteral("id")).toInt();
            const QString brush = named.value(QStringLiteral("brush")).toString();
            const QString kind = named.value(QStringLiteral("kind")).toString();
            const int row = otb ? otb->rowForServerId(id) : rowsById.value(id, -1);
            if (row < 0 || !acceptsRow(m_sourceModel->index(row, 0), brush, kind)) continue;
            if (brush.isEmpty()) {
                if (seenRawIds.contains(id)) continue;
                seenRawIds.insert(id);
            }
            m_rows.append(Row{row, brush, kind});
        }
    } else if (m_sourceModel) {
        const bool restrictIds = m_mode == QLatin1String("ids");
        for (int row = 0; row < m_sourceModel->rowCount(); ++row) {
            const auto index = m_sourceModel->index(row, 0);
            if (restrictIds && !m_ids.contains(index.data(OtbReader::ServerIdRole).toInt())) continue;
            if (acceptsRow(index, {}, {})) m_rows.append(Row{row, {}, {}});
        }
    }
    for (int row = 0; row < m_rows.size(); ++row) {
        const int id = serverIdAtRow(row);
        if (!m_firstRowsById.contains(id)) m_firstRowsById.insert(id, row);
        const QString &brush = m_rows.at(row).brush;
        if (!brush.isEmpty()) m_rowsByBrush.insert(brush, row);
    }
    endResetModel();
}
