#include "mapview.h"
#include "mapview_p.h"

#include <QPainter>
#include <QRandomGenerator>
#include <algorithm>
#include <cmath>
#include <random>

namespace {
constexpr int kMaxProposalTiles = 10000;
constexpr int kMaxOperations = 5000;
constexpr int kMaxOperationSide = 256;
constexpr int kMaxTileItems = 100;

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

struct AiOperation {
    QString type;
    QRect area;
    int z = 0;
    QString brush;
    QVector<quint16> itemIds;
    QVector<int> chances;
    int count = 0;
};

bool wholeNumber(const QJsonValue &value, int minimum, int maximum, int &result)
{
    const double number = value.toDouble(-1);
    if (!value.isDouble() || number < minimum || number > maximum || number != std::floor(number))
        return false;
    result = static_cast<int>(number);
    return true;
}

/** Reads one operation. Returns an error the AI can act on, or an empty string. */
QString parseOperation(const QJsonObject &source, AiOperation &operation)
{
    static const QStringList types{QStringLiteral("set_ground"), QStringLiteral("add_item"),
        QStringLiteral("remove_item"), QStringLiteral("clear_items"), QStringLiteral("clear_tile")};
    operation.type = source.value(QStringLiteral("type")).toString();
    if (!types.contains(operation.type)) return QStringLiteral("unknown type \"%1\"").arg(operation.type);

    int x = 0, y = 0, width = 1, height = 1;
    if (!wholeNumber(source.value(QStringLiteral("x")), 0, 65535, x)
        || !wholeNumber(source.value(QStringLiteral("y")), 0, 65535, y)
        || !wholeNumber(source.value(QStringLiteral("z")), 0, 15, operation.z))
        return QStringLiteral("x, y and z must be whole map coordinates");
    if ((source.contains(QStringLiteral("width"))
            && !wholeNumber(source.value(QStringLiteral("width")), 1, kMaxOperationSide, width))
        || (source.contains(QStringLiteral("height"))
            && !wholeNumber(source.value(QStringLiteral("height")), 1, kMaxOperationSide, height)))
        return QStringLiteral("width and height must be from 1 to %1").arg(kMaxOperationSide);
    operation.area = QRect(x, y, width, height);

    if (operation.type.startsWith(QLatin1String("clear_"))) return {};
    operation.brush = source.value(QStringLiteral("brush")).toString();
    if (!operation.brush.isEmpty())
        return operation.type == QLatin1String("set_ground")
            ? QString()
            : QStringLiteral("brush works only with set_ground");
    QJsonArray ids = source.value(QStringLiteral("item_ids")).toArray();
    if (ids.isEmpty()) ids.append(source.value(QStringLiteral("item_id")));
    for (const QJsonValue &value : std::as_const(ids)) {
        int id = 0;
        if (!wholeNumber(value, 1, 65535, id)) return QStringLiteral("item_id or item_ids is required");
        operation.itemIds.append(static_cast<quint16>(id));
    }
    if (source.contains(QStringLiteral("count"))
        && !wholeNumber(source.value(QStringLiteral("count")), 1, 255, operation.count))
        return QStringLiteral("count must be from 1 to 255");
    operation.chances.fill(1, operation.itemIds.size());
    return {};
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

bool MapView::inAiEditArea(int x, int y, int z) const
{
    return m_selectionController.selected().contains(selKey(x, y, z))
        || (z == m_selectionController.selectedBoxFloor && m_selectionController.selectedBox.contains(x, y));
}

bool MapView::aiMayEdit(int x, int y, int z, const AiLimits &limits) const
{
    if (limits.selectionOnly && !inAiEditArea(x, y, z)) return false;
    const OtbmTile *tile = m_otbm->tileAt(x, y, z);
    return !limits.protectContent || !tile || !hasProtectedContent(*tile);
}

int MapView::stageAiBorders(QHash<quint64, OtbmTile> &staged, const QSet<quint64> &cleared,
    const QSet<quint64> &handmade, const AiLimits &limits) const
{
    const BrushStore *store = m_brushController.store();
    if (!store || !store->hasData()) return 0;
    const auto groundBrush = [&](const OtbmTile *tile) {
        const int id = groundServerIdAt(tile);
        return id > 0 ? store->groundBrushForServerId(id) : QString();
    };
    const auto currentTile = [&](int x, int y, int z) {
        const auto tile = staged.constFind(selKey(x, y, z));
        return tile != staged.cend() ? &*tile : m_otbm->tileAt(x, y, z);
    };
    const QRect mapArea(0, 0, m_otbm->width(), m_otbm->height());

    QSet<quint64> candidates = cleared;
    for (auto it = staged.cbegin(); it != staged.cend(); ++it) {
        if (groundBrush(&*it) == groundBrush(m_otbm->tileAt(it->x, it->y, it->z))) continue;
        for (int y = it->y - 1; y <= it->y + 1; ++y)
            for (int x = it->x - 1; x <= it->x + 1; ++x)
                if (mapArea.contains(x, y)) candidates.insert(selKey(x, y, it->z));
    }
    candidates.subtract(handmade);

    int skipped = 0;
    for (const quint64 key : std::as_const(candidates)) {
        const int x = selX(key), y = selY(key), z = selZ(key);
        const OtbmTile *tile = currentTile(x, y, z);
        QStringList neighbours;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                if (dx || dy) neighbours.append(groundBrush(currentTile(x + dx, y + dy, z)));

        QVector<int> before;
        bool optional = m_optionalBorderTiles.contains(key);
        if (tile)
            for (const OtbmMapItem &item : tile->items) {
                if (store->isManagedBorderItem(item.server_id)) before.append(item.server_id);
                optional |= store->isOptionalBorderItem(item.server_id);
            }
        QVector<int> after = borderItemsFor(groundBrush(tile), neighbours, optional);
        after.removeIf([this](int id) { return m_otb->clientIdForServerId(id) <= 0; });
        if (after == before) continue;
        if (!aiMayEdit(x, y, z, limits)) {
            ++skipped;
            continue;
        }

        OtbmTile bordered = tile ? *tile : OtbmTile{};
        bordered.x = static_cast<uint16_t>(x);
        bordered.y = static_cast<uint16_t>(y);
        bordered.z = static_cast<uint8_t>(z);
        auto &items = bordered.items;
        for (int i = static_cast<int>(items.size()) - 1; i >= 0; --i)
            if (store->isManagedBorderItem(items[static_cast<size_t>(i)].server_id))
                items.erase(items.begin() + i);
        int index = !items.empty() && itemCategory(items[0].server_id) == 0 ? 1 : 0;
        for (int id : std::as_const(after))
            items.insert(items.begin() + index++, m_otbm->makeItem(static_cast<uint16_t>(id)));
        staged.insert(key, std::move(bordered));
    }
    return skipped;
}

bool MapView::hasProtectedContent(const OtbmTile &tile)
{
    return tile.is_house || !tile.zone_ids.empty() || !tile.creature_name.isEmpty() || tile.spawn_radius > 0
        || std::any_of(
            tile.items.begin(), tile.items.end(), [](const OtbmMapItem &item) { return bool(item.extra); });
}

QJsonObject MapView::proposeAiChanges(
    const QJsonArray &operations, const AiLimits &limits, bool automaticBorders)
{
    if (!m_otbm || !m_otbm->isLoaded() || !m_otb || !m_otb->isLoaded())
        return failure(QStringLiteral("No map with a client is open in DME."));
    if (operations.isEmpty() || operations.size() > kMaxOperations)
        return failure(QStringLiteral("Send from 1 to %1 operations.").arg(kMaxOperations));
    if (editingStrokeActive() || m_selectionController.moving())
        return failure(QStringLiteral("The user is editing the map right now. Try again in a moment."));
    if (luaPreviewActive() && !m_aiProposal)
        return failure(QStringLiteral(
            "Another preview is open in DME. Ask the user to apply or close the generator preview first."));
    if (limits.selectionOnly && aiEditArea().isEmpty())
        return failure(
            QStringLiteral("Nothing is selected in DME and changes are allowed only in the selection. "
                           "Ask the user to select an area on the map."));

    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    QHash<quint64, OtbmTile> staged;
    QSet<quint64> outside, protectedTiles, cleared, handmadeBorders;
    const BrushStore *store = m_brushController.store();
    for (int index = 0; index < operations.size(); ++index) {
        AiOperation operation;
        QString error = parseOperation(operations.at(index).toObject(), operation);
        if (error.isEmpty() && !operation.brush.isEmpty()) {
            if (store)
                for (const auto &[id, chance] : store->groundBrushItems(operation.brush)) {
                    if (chance <= 0 || m_otb->clientIdForServerId(id) <= 0) continue;
                    operation.itemIds.append(static_cast<quint16>(id));
                    operation.chances.append(chance);
                }
            if (operation.itemIds.isEmpty())
                error = QStringLiteral("there is no ground brush \"%1\" in this client, use list_brushes")
                            .arg(operation.brush);
        }
        for (quint16 id : std::as_const(operation.itemIds)) {
            if (!error.isEmpty() || operation.type == QLatin1String("remove_item")) break;
            const bool ground = itemCategory(id) == 0;
            if (m_otb->clientIdForServerId(id) <= 0)
                error = QStringLiteral("item %1 does not exist in this client").arg(id);
            else if (operation.type == QLatin1String("set_ground") && !ground)
                error = QStringLiteral("item %1 is not a ground item, use add_item").arg(id);
            else if (operation.type == QLatin1String("add_item") && ground)
                error = QStringLiteral("item %1 is a ground item, use set_ground").arg(id);
        }
        const QRect mapArea(0, 0, std::max(1, m_otbm->width()), std::max(1, m_otbm->height()));
        if (error.isEmpty() && !mapArea.contains(operation.area))
            error = QStringLiteral("the area leaves the map, which is %1 x %2 tiles")
                        .arg(m_otbm->width())
                        .arg(m_otbm->height());
        if (!error.isEmpty())
            return failure(
                QStringLiteral("Operation %1: %2. Nothing was proposed.").arg(index + 1).arg(error));

        const bool editsBorders = store
            && std::any_of(operation.itemIds.begin(), operation.itemIds.end(),
                [store](quint16 id) { return store->isManagedBorderItem(id); });
        std::discrete_distribution<int> pickItem(operation.chances.begin(), operation.chances.end());

        for (int y = operation.area.top(); y <= operation.area.bottom(); ++y)
            for (int x = operation.area.left(); x <= operation.area.right(); ++x) {
                const quint64 key = selKey(x, y, operation.z);
                if (limits.selectionOnly && !inAiEditArea(x, y, operation.z)) {
                    outside.insert(key);
                    continue;
                }
                const OtbmTile *current = m_otbm->tileAt(x, y, operation.z);
                if (limits.protectContent && current && hasProtectedContent(*current)) {
                    protectedTiles.insert(key);
                    continue;
                }
                auto tile = staged.find(key);
                if (tile == staged.end()) {
                    if (staged.size() >= kMaxProposalTiles)
                        return failure(
                            QStringLiteral("A proposal can change at most %1 tiles.").arg(kMaxProposalTiles));
                    OtbmTile copy = current ? *current : OtbmTile{};
                    copy.x = static_cast<uint16_t>(x);
                    copy.y = static_cast<uint16_t>(y);
                    copy.z = static_cast<uint8_t>(operation.z);
                    tile = staged.insert(key, std::move(copy));
                }
                if (editsBorders) handmadeBorders.insert(key);
                if (operation.type == QLatin1String("clear_items")) cleared.insert(key);
                auto &items = tile->items;
                const auto eraseItems = [&items](auto matches) {
                    for (int i = static_cast<int>(items.size()) - 1; i >= 0; --i)
                        if (matches(items[static_cast<size_t>(i)])) items.erase(items.begin() + i);
                };
                if (operation.type == QLatin1String("clear_tile")) {
                    items.clear();
                } else if (operation.type == QLatin1String("clear_items")) {
                    eraseItems([this](const OtbmMapItem &item) { return itemCategory(item.server_id) != 0; });
                } else if (operation.type == QLatin1String("remove_item")) {
                    eraseItems(
                        [&](const OtbmMapItem &item) { return operation.itemIds.contains(item.server_id); });
                } else {
                    const quint16 id = operation.itemIds.at(pickItem(*QRandomGenerator::global()));
                    OtbmMapItem item = m_otbm->makeItem(id);
                    item.is_ground = itemCategory(id) == 0;
                    if (operation.count > 0 && item.has_subtype_attribute)
                        item.count = static_cast<uint16_t>(operation.count);
                    const StackPosition position = stackPositionFor(&*tile, id);
                    if (position.replace)
                        items[static_cast<size_t>(position.index)] = std::move(item);
                    else if (items.size() >= kMaxTileItems)
                        return failure(QStringLiteral("Tile %1, %2, %3 would hold more than %4 items.")
                                           .arg(x)
                                           .arg(y)
                                           .arg(operation.z)
                                           .arg(kMaxTileItems));
                    else
                        items.insert(items.begin() + position.index, std::move(item));
                }
            }
    }

    const int skippedBorders
        = automaticBorders ? stageAiBorders(staged, cleared, handmadeBorders, limits) : 0;

    auto proposal = std::make_unique<AiProposal>();
    for (auto it = staged.begin(); it != staged.end(); ++it) {
        const OtbmTile *current = m_otbm->tileAt(it->x, it->y, it->z);
        const OtbmTile original = current ? *current : OtbmTile{};
        if (sameItems(original.items, it->items)) continue;
        const QRect cell(it->x, it->y, 1, 1);
        proposal->area |= cell;
        proposal->floors.insert(it->z);
        proposal->original.push_back(original);
        proposal->tiles.push_back(*it);
    }
    QJsonObject result{{QStringLiteral("skippedOutside"), outside.size()},
        {QStringLiteral("skippedProtected"), protectedTiles.size()},
        {QStringLiteral("skippedBorders"), skippedBorders}};
    if (proposal->tiles.empty()) {
        result.insert(QStringLiteral("error"),
            QStringLiteral(
                "The operations change nothing. %1 tiles are outside the selection and %2 are protected.")
                .arg(outside.size())
                .arg(protectedTiles.size()));
        return result;
    }

    m_aiProposal = std::move(proposal);
    showAiProposal(true);
    result.insert(QStringLiteral("tiles"), static_cast<int>(m_aiProposal->tiles.size()));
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
    if (!m_aiProposal) return;
    m_aiProposal.reset();
    clearLuaPreview();
    emit aiProposalChanged();
}

QImage MapView::renderAiView(const QRect &area, int z, bool withProposal)
{
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    if (!m_otbm || m_atlasBuilding) return {};

    QHash<quint64, const OtbmTile *> proposed;
    if (withProposal && m_aiProposal)
        for (const OtbmTile &tile : m_aiProposal->tiles)
            proposed.insert(selKey(tile.x, tile.y, tile.z), &tile);

    // Large sprites reach up and left, so tiles just past the south and east edges are drawn too.
    constexpr int kSpriteReach = 2;
    std::vector<QuadRef> quads;
    for (int y = area.top(); y <= area.bottom() + kSpriteReach; ++y)
        for (int x = area.left(); x <= area.right() + kSpriteReach; ++x)
            appendItemQuads(proposed.value(selKey(x, y, z), m_otbm->tileAt(x, y, z)), quads);

    QImage picture(area.size() * kSprite, QImage::Format_RGB32);
    picture.fill(Qt::black);
    QPainter painter(&picture);
    const QPoint origin = area.topLeft() * kSprite;
    const std::vector<QRect> &atlasSlots = m_atlasService.atlasSlots();
    for (const QuadRef &quad : quads)
        painter.drawImage(QPoint(quad.worldX, quad.worldY) - origin, m_atlasService.image(),
            atlasSlots[static_cast<size_t>(quad.atlasSlot)]);
    return picture;
}
