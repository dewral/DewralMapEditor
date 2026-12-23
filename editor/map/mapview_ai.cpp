#include "mapview.h"
#include "mapview_p.h"

#include "aioperation.h"

#include <algorithm>

namespace {
bool sameItem(const OtbmMapItem &a, const OtbmMapItem &b);

template <typename Items> bool sameItems(const Items &a, const Items &b)
{
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), sameItem);
}

bool sameItem(const OtbmMapItem &a, const OtbmMapItem &b)
{
    if (a.server_id != b.server_id || a.count != b.count || a.subtype_attribute != b.subtype_attribute
        || a.has_subtype_attribute != b.has_subtype_attribute || bool(a.extra) != bool(b.extra))
        return false;
    if (!a.extra) return true;
    const OtbmItemExtra &x = *a.extra;
    const OtbmItemExtra &y = *b.extra;
    return x.text == y.text && x.description == y.description && x.has_teleport == y.has_teleport
        && x.tele_x == y.tele_x && x.tele_y == y.tele_y && x.tele_z == y.tele_z && x.door_id == y.door_id
        && x.tier == y.tier && x.podium_raw == y.podium_raw && x.has_attribute_map == y.has_attribute_map
        && x.attribute_map == y.attribute_map && x.depot_id == y.depot_id && x.action_id == y.action_id
        && x.unique_id == y.unique_id && sameItems(a.childItems(), b.childItems());
}

QJsonObject failure(const QString &error)
{
    return {{QStringLiteral("error"), error}};
}
}

QVariantMap MapView::aiEditArea() const
{
    const QRect &box = m_selectionController.selectedBox;
    QRect bounds;
    int floorNumber = m_selectionController.selectedBoxFloor;
    int tiles = 0;
    if (!box.isNull()) {
        bounds = box;
        tiles = box.width() * box.height();
    }
    for (quint64 key : m_selectionController.selected()) {
        const QPoint position(selX(key), selY(key));
        if (tiles == 0) floorNumber = selZ(key);
        if (selZ(key) != m_selectionController.selectedBoxFloor || !box.contains(position)) ++tiles;
        bounds |= QRect(position, QSize(1, 1));
    }
    if (tiles == 0) return {};
    return {{QStringLiteral("x"), bounds.x()}, {QStringLiteral("y"), bounds.y()},
        {QStringLiteral("z"), floorNumber}, {QStringLiteral("width"), bounds.width()},
        {QStringLiteral("height"), bounds.height()}, {QStringLiteral("tiles"), tiles}};
}

bool MapView::inAiEditArea(int x, int y, int z, bool allFloors) const
{
    const QSet<quint64> &selected = m_selectionController.selected();
    if (!allFloors)
        return selected.contains(selKey(x, y, z))
            || (z == m_selectionController.selectedBoxFloor
                && m_selectionController.selectedBox.contains(x, y));
    if (m_selectionController.selectedBox.contains(x, y)) return true;
    for (int floorNumber = 0; floorNumber < 16; ++floorNumber)
        if (selected.contains(selKey(x, y, floorNumber))) return true;
    return false;
}

bool MapView::aiMayEdit(int x, int y, int z, const AiLimits &limits) const
{
    if (limits.selectionOnly && !inAiEditArea(x, y, z, limits.allFloors)) return false;
    const OtbmTile *tile = m_otbm->tileAt(x, y, z);
    return !limits.protectContent || !tile || !hasProtectedContent(*tile);
}

bool MapView::hasProtectedContent(const OtbmTile &tile)
{
    return tile.is_house || !tile.zone_ids.empty() || !tile.creature_name.isEmpty() || tile.spawn_radius > 0
        || std::any_of(
            tile.items.begin(), tile.items.end(), [](const OtbmMapItem &item) { return bool(item.extra); });
}

const MapView::AiProposal *MapView::latestAiProposal() const
{
    return m_aiDraft ? m_aiDraft.get() : m_aiProposal.get();
}

QJsonObject MapView::proposeAiChanges(
    const QJsonArray &operations, const AiLimits &limits, const AiProposalOptions &options)
{
    if (!m_otbm || !m_otbm->isLoaded() || !m_otb || !m_otb->isLoaded())
        return failure(QStringLiteral("No map with a client is open in DME."));
    if (editingStrokeActive() || m_selectionController.moving())
        return failure(QStringLiteral("The user is editing the map right now. Try again in a moment."));
    if (!options.draft && luaPreviewActive() && !m_aiProposal)
        return failure(QStringLiteral(
            "Another preview is open in DME. Ask the user to apply or close the generator preview first."));
    if (limits.selectionOnly && aiEditArea().isEmpty())
        return failure(
            QStringLiteral("Nothing is selected in DME and changes are allowed only in the selection. "
                           "Ask the user to select an area on the map."));
    const AiProposal *base = options.extend ? latestAiProposal() : nullptr;
    if (options.extend && !base)
        return failure(QStringLiteral("There is no draft or waiting proposal to extend."));
    const quint32 seed = options.seed.value_or(QRandomGenerator::global()->generate());
    QVector<AiOperation> steps;
    if (!base || !operations.isEmpty()) {
        const QString error = AiOperation::readAll(operations, steps, seed, options.origin);
        if (!error.isEmpty()) return failure(error);
    }

    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    AiDraft draft;
    draft.random.seed(seed);
    draft.groveSeed = seed;
    if (base) {
        draft.marks = base->marks;
        int editedByUser = 0;
        for (size_t i = 0; i < base->tiles.size(); ++i) {
            const OtbmTile &tile = base->tiles[i];
            const OtbmTile *current = m_otbm->tileAt(tile.x, tile.y, tile.z);
            if (!sameItems(base->original[i].items, current ? current->items : OtbmTile{}.items))
                ++editedByUser;
            else if (aiMayEdit(tile.x, tile.y, tile.z, limits))
                draft.tiles.insert(selKey(tile.x, tile.y, tile.z), tile);
        }
        if (editedByUser)
            draft.notes.append(QStringLiteral("The user edited %1 tiles under your changes. They are back to "
                                              "the version of the user, look at them again.")
                                   .arg(editedByUser));
    }
    bool bordersPending = false;
    for (AiOperation &operation : steps) {
        // Scattered objects keep off occupied tiles, so rocks and shores of new ground have to be there first.
        if (options.borders && bordersPending && operation.chance < 100) {
            stageAiBorders(draft, limits);
            bordersPending = false;
        }
        bordersPending |= operation.type == QLatin1String("set_ground");
        QString error = prepareAiOperation(operation);
        if (error.isEmpty()) error = stageAiOperation(operation, draft, limits);
        if (!error.isEmpty()) return failure(error + QStringLiteral(" Nothing was proposed."));
    }
    if (!draft.onImpassableGround.isEmpty())
        draft.notes.append(
            QStringLiteral("%1 items lie on ground that nobody can walk on, such as water: %2.")
                .arg(draft.onImpassableGround.size())
                .arg(draft.onImpassableGround.mid(0, 5).join(QStringLiteral("; "))));
    joinAiPieces(draft, limits);
    stageAiDoors(draft);
    const int skippedBorders = options.borders ? stageAiBorders(draft, limits) : 0;
    clearAiLandings(draft, limits);
    noteAiFloorLinks(draft);

    auto proposal = std::make_unique<AiProposal>();
    for (auto it = draft.tiles.begin(); it != draft.tiles.end(); ++it) {
        const OtbmTile *current = m_otbm->tileAt(it->x, it->y, it->z);
        const OtbmTile original = current ? *current : OtbmTile{};
        if (sameItems(original.items, it->items)) continue;
        proposal->area |= QRect(it->x, it->y, 1, 1);
        proposal->floors.insert(it->z);
        proposal->original.push_back(original);
        proposal->tiles.push_back(*it);
    }
    proposal->marks = std::move(draft.marks);
    QJsonObject result{{QStringLiteral("skippedOutside"), draft.outside.size()},
        {QStringLiteral("skippedProtected"), draft.protectedTiles.size()},
        {QStringLiteral("skippedBorders"), skippedBorders},
        {QStringLiteral("notes"), QJsonArray::fromStringList(draft.notes)}};
    if (proposal->tiles.empty()) {
        QStringList reasons{QStringLiteral(
            "The operations change nothing. %1 tiles are outside the selection and %2 are protected.")
                                .arg(draft.outside.size())
                                .arg(draft.protectedTiles.size())};
        reasons += draft.notes;
        result.insert(QStringLiteral("error"), reasons.join(QLatin1Char('\n')));
        return result;
    }

    result.insert(QStringLiteral("tiles"), static_cast<int>(proposal->tiles.size()));
    if (options.draft) {
        QSet<uint16_t> itemIds;
        for (const OtbmTile &tile : proposal->tiles)
            for (const OtbmMapItem &item : tile.items) itemIds.insert(item.server_id);
        m_aiDraft = std::move(proposal);
        for (uint16_t id : std::as_const(itemIds)) ensureItemSprites(id);
        return result;
    }
    m_aiDraft.reset();
    m_aiProposal = std::move(proposal);
    showAiProposal(true);
    return result;
}

void MapView::showAiProposal(bool shown)
{
    if (!m_aiProposal) return;
    m_aiProposalUpdating = true;
    clearLuaPreview();
    if (shown) showPreviewTiles(m_aiProposal->tiles);
    m_aiProposalUpdating = false;
    m_aiProposal->shown = shown;
    emit aiProposalChanged();
}

QVariantMap MapView::aiProposalArea() const
{
    if (!m_aiProposal) return {};
    const QRect &area = m_aiProposal->area;
    QVariantList floors;
    for (int z = 0; z < 16; ++z)
        if (m_aiProposal->floors.contains(z)) floors.append(z);
    return {{QStringLiteral("x"), area.x()}, {QStringLiteral("y"), area.y()},
        {QStringLiteral("width"), area.width()}, {QStringLiteral("height"), area.height()},
        {QStringLiteral("floors"), floors},
        {QStringLiteral("tiles"), static_cast<int>(m_aiProposal->tiles.size())}};
}

QString MapView::applyAiProposal()
{
    if (!m_aiProposal || !m_otbm) return QStringLiteral("There is no proposal to apply.");
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    const std::unique_ptr<AiProposal> proposal = std::move(m_aiProposal);
    clearLuaPreview();
    emit aiProposalChanged();

    for (size_t i = 0; i < proposal->tiles.size(); ++i) {
        const OtbmTile &tile = proposal->tiles[i];
        const OtbmTile *current = m_otbm->tileAt(tile.x, tile.y, tile.z);
        const bool unchanged = current ? sameItems(current->items, proposal->original[i].items)
                                       : proposal->original[i].items.empty();
        if (!unchanged)
            return QStringLiteral("The map changed at %1, %2, %3 after this proposal was made.")
                .arg(tile.x)
                .arg(tile.y)
                .arg(tile.z);
    }

    QSet<uint16_t> itemIds;
    beginEditBatch();
    m_otbm->beginUndoGroup();
    for (const OtbmTile &tile : proposal->tiles) {
        const OtbmTile *current = m_otbm->tileAt(tile.x, tile.y, tile.z);
        const int previousCount = current ? static_cast<int>(current->items.size()) : 0;
        for (int i = previousCount - 1; i >= 0; --i) m_otbm->removeItemAt(tile.x, tile.y, tile.z, i);
        int index = 0;
        for (const OtbmMapItem &item : tile.items) {
            m_otbm->placeItem(tile.x, tile.y, tile.z, item, index++, false, item.is_ground);
            itemIds.insert(item.server_id);
        }
        onTileEdited(tile.x, tile.y, tile.z);
    }
    m_otbm->endUndoGroup();
    endEditBatch();
    for (uint16_t id : itemIds) ensureItemSprites(id);
    refreshAfterEdit(0);
    return {};
}

void MapView::dropAiProposal()
{
    m_aiDraft.reset();
    if (!m_aiProposal) return;
    m_aiProposal.reset();
    clearLuaPreview();
    emit aiProposalChanged();
}
