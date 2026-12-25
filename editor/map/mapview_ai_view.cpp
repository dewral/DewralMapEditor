#include "flooritems.h"
#include "lightfield.h"
#include "mapview.h"
#include "mapview_p.h"

#include <QPainter>
#include <QQueue>
#include <algorithm>

namespace {
constexpr int kGroundFloor = 7;
constexpr int kLightReach = 12;
/** Darkness of the picture: dark enough to show missing light, bright enough to recognise the map. */
constexpr int kDarkness = 45;
constexpr int kMinimumLight = 60;
constexpr int kMinimumBareSide = 5;
constexpr int kMaxBareSquares = 3;
constexpr int kMinimumStraightBorder = 9;
constexpr int kMinimumNarrowStrip = 4;

int lowestVisibleFloor(int z)
{
    return z <= kGroundFloor ? kGroundFloor : std::min(15, z + 2);
}

uint32_t gray(int level)
{
    return 0xff000000u | uint32_t(level) | uint32_t(level) << 8 | uint32_t(level) << 16;
}

/** Splits the tiles of a floor that meet a condition into groups that touch each other. */
QVector<MapView::AiAccess::Region> touchingGroups(
    const QRect &area, int z, const std::function<bool(const QPoint &)> &belongs)
{
    QVector<MapView::AiAccess::Region> regions;
    QSet<QPoint> grouped;
    for (int y = area.top(); y <= area.bottom(); ++y)
        for (int x = area.left(); x <= area.right(); ++x) {
            const QPoint first(x, y);
            if (grouped.contains(first) || !belongs(first)) continue;
            MapView::AiAccess::Region region{z, QRect(first, QSize(1, 1)), first, 0};
            QQueue<QPoint> group;
            group.enqueue(first);
            grouped.insert(first);
            while (!group.isEmpty()) {
                const QPoint tile = group.dequeue();
                ++region.tiles;
                region.bounds |= QRect(tile, QSize(1, 1));
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        const QPoint next = tile + QPoint(dx, dy);
                        if (!area.contains(next) || grouped.contains(next) || !belongs(next)) continue;
                        grouped.insert(next);
                        group.enqueue(next);
                    }
            }
            regions.append(region);
        }
    return regions;
}
}

bool MapView::isAiWalkable(const OtbmTile *tile) const
{
    if (!tile) return false;
    const BrushStore *store = m_brushController.store();
    bool hasGround = false;
    for (const OtbmMapItem &item : tile->items) {
        const int id = item.server_id;
        hasGround = hasGround || item.is_ground || m_otb->isClientGroundForServerId(id);
        const bool blocks = m_otb->isClientUnpassableForServerId(id) || m_otb->isUnpassableForServerId(id);
        if (blocks && !(store && store->isPassableDoor(id))) return false;
    }
    return hasGround;
}

std::vector<uint32_t> MapView::aiLight(const QRect &area, int z, int lowestFloor, uint32_t ambient,
    const std::function<const OtbmTile *(int, int, int)> &tileAt) const
{
    std::vector<LightField::Source> lights;
    std::vector<size_t> firstLight(static_cast<size_t>(area.width()) * area.height(), 0);
    for (int floorNumber = lowestFloor; floorNumber >= z; --floorNumber) {
        const int shift = floorNumber - z;
        const size_t floorStart = lights.size();
        for (int y = area.top() - kLightReach; y <= area.bottom() + kLightReach; ++y)
            for (int x = area.left() - kLightReach; x <= area.right() + kLightReach; ++x) {
                const OtbmTile *tile = tileAt(x - shift, y - shift, floorNumber);
                if (!tile) continue;
                for (const OtbmMapItem &item : tile->items) {
                    const int clientId = m_otb->clientIdForServerId(item.server_id);
                    const ClientItem *client
                        = clientId > 0 ? m_dat->itemByClientId(static_cast<uint16_t>(clientId)) : nullptr;
                    if (!client) continue;
                    // A solid floor hides the light of everything below it.
                    if (area.contains(x, y) && m_otb->isClientGroundForServerId(item.server_id)
                        && !client->has(ClientProperty::Translucent))
                        firstLight[static_cast<size_t>(y - area.top()) * area.width() + (x - area.left())]
                            = floorStart;
                    if (client->has(ClientProperty::Light) && client->light_level > 0)
                        lights.push_back({double(x), double(y), client->light_color,
                            std::min<int>(client->light_level, kLightReach)});
                }
            }
    }
    return LightField::sample(
        area.width(), area.height(), area.left(), area.top(), ambient, lights, &firstLight);
}

MapView::AiTiles MapView::aiTiles(bool withProposal) const
{
    QHash<quint64, const OtbmTile *> proposed;
    if (const AiProposal *proposal = withProposal ? latestAiProposal() : nullptr)
        for (const OtbmTile &tile : proposal->tiles) proposed.insert(selKey(tile.x, tile.y, tile.z), &tile);
    return [this, proposed](int x, int y, int z) {
        const auto tile = proposed.constFind(selKey(x, y, z));
        return tile != proposed.cend() ? *tile : m_otbm->tileAt(x, y, z);
    };
}

QImage MapView::renderAiView(const QRect &area, int z, const AiViewOptions &options)
{
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    if (!m_otbm || !m_otb || !m_dat || m_atlasBuilding) return {};

    const AiTiles tileAt = aiTiles(options.withProposal);

    QImage picture(area.size() * kSprite, QImage::Format_RGB32);
    picture.fill(Qt::black);
    QPainter painter(&picture);
    const std::vector<QRect> &atlasSlots = m_atlasService.atlasSlots();
    const int lowestFloor = options.floorsBelow ? lowestVisibleFloor(z) : z;
    // Large sprites reach up and left, so tiles just past the south and east edges are drawn too.
    constexpr int kSpriteReach = 2;
    for (int floorNumber = lowestFloor; floorNumber >= z; --floorNumber) {
        const int shift = floorNumber - z;
        std::vector<QuadRef> quads;
        for (int y = area.top() - shift; y <= area.bottom() - shift + kSpriteReach; ++y)
            for (int x = area.left() - shift; x <= area.right() - shift + kSpriteReach; ++x)
                appendItemQuads(tileAt(x, y, floorNumber), quads);
        const QPoint origin = (area.topLeft() - QPoint(shift, shift)) * kSprite;
        for (const QuadRef &quad : quads)
            painter.drawImage(QPoint(quad.worldX, quad.worldY) - origin, m_atlasService.image(),
                atlasSlots[static_cast<size_t>(quad.atlasSlot)]);
    }

    if (options.light) {
        const std::vector<uint32_t> cells = aiLight(area, z, lowestFloor, gray(kDarkness), tileAt);
        QImage light(area.size(), QImage::Format_RGB32);
        for (int y = 0; y < light.height(); ++y)
            for (int x = 0; x < light.width(); ++x) {
                const uint32_t cell = cells[static_cast<size_t>(y) * light.width() + x];
                light.setPixel(x, y, qRgb(cell & 255, cell >> 8 & 255, cell >> 16 & 255));
            }
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.setCompositionMode(QPainter::CompositionMode_Multiply);
        painter.drawImage(picture.rect(), light);
    }
    return picture;
}

void MapView::checkAiEdges(const AiTiles &tileAt, const QRect &area, int z, AiAccess &access) const
{
    struct Ground {
        QString brush;
        bool exists = false;
        bool walkable = false;
        bool border = false;
        bool wall = false;
    };

    const BrushStore *store = m_brushController.store();
    if (!store) return;

    // One more tile on every side shows how the area ends.
    const QRect seen = area.adjusted(-1, -1, 1, 1);
    std::vector<Ground> grounds;
    grounds.reserve(static_cast<size_t>(seen.width()) * seen.height());
    for (int y = seen.top(); y <= seen.bottom(); ++y)
        for (int x = seen.left(); x <= seen.right(); ++x) {
            Ground ground;
            if (const OtbmTile *tile = tileAt(x, y, z)) {
                const int id = groundServerIdAt(tile);
                ground.brush = store->groundBrushForServerId(id);
                ground.exists = id > 0;
                ground.walkable = ground.exists && !m_otb->isClientUnpassableForServerId(id)
                    && !m_otb->isUnpassableForServerId(id);
                for (const OtbmMapItem &item : tile->items) {
                    ground.border |= store->isManagedBorderItem(item.server_id);
                    ground.wall |= store->isWallBrushItem(item.server_id);
                }
            }
            grounds.push_back(std::move(ground));
        }
    const auto groundAt = [&](const QPoint &tile) -> const Ground & {
        return grounds[static_cast<size_t>(tile.y() - seen.top()) * seen.width() + (tile.x() - seen.left())];
    };

    const auto collect = [&](QVector<AiAccess::Region> &runs, const auto &isEdge, const auto &isSameKind) {
        const auto scan = [&](const QPoint &start, const QPoint &along, const QPoint &across, int lines,
                              int length) {
            for (int line = 0; line < lines; ++line) {
                int run = 0;
                for (int place = 0; place <= length; ++place) {
                    const QPoint tile = start + across * line + along * place, previous = tile - along;
                    const bool edge = place < length && isEdge(groundAt(tile), groundAt(tile + across));
                    const bool continues = edge && run > 0 && isSameKind(groundAt(tile), groundAt(previous))
                        && isSameKind(groundAt(tile + across), groundAt(previous + across));
                    if (run >= kMinimumStraightBorder && !continues) {
                        const QPoint last = groundAt(previous).exists ? previous : previous + across;
                        runs.append({z, QRect(last - along * (run - 1), last), last, run});
                    }
                    run = continues ? run + 1 : edge;
                }
            }
        };
        scan(area.topLeft() - QPoint(0, 1), QPoint(1, 0), QPoint(0, 1), area.height() + 1, area.width());
        scan(area.topLeft() - QPoint(1, 0), QPoint(0, 1), QPoint(1, 0), area.width() + 1, area.height());
    };
    const auto endsAtNothing = [z](const Ground &first, const Ground &second) {
        return z == kGroundFloor && first.exists != second.exists;
    };
    collect(
        access.straight,
        [&](const Ground &first, const Ground &second) {
            return first.brush != second.brush && (first.border || second.border) && !first.wall
                && !second.wall && !endsAtNothing(first, second);
        },
        [](const Ground &a, const Ground &b) { return a.brush == b.brush; });
    collect(
        access.cutOff,
        [&](const Ground &first, const Ground &second) {
            return endsAtNothing(first, second) && (first.walkable || second.walkable) && !first.wall
                && !second.wall;
        },
        [](const Ground &a, const Ground &b) { return a.exists == b.exists; });

    const auto isNarrow = [&](const QPoint &tile) {
        const Ground &ground = groundAt(tile);
        if (!ground.walkable || !ground.border || ground.wall) return false;
        const auto liesBetween = [&](const QPoint &step) {
            const Ground &first = groundAt(tile - step), &second = groundAt(tile + step);
            return first.exists && second.exists && first.brush != ground.brush
                && second.brush != ground.brush && (first.walkable || second.walkable);
        };
        return liesBetween(QPoint(1, 0)) || liesBetween(QPoint(0, 1));
    };
    for (const AiAccess::Region &strip : touchingGroups(area, z, isNarrow))
        if (strip.tiles >= kMinimumNarrowStrip) access.narrow.append(strip);

    if (z >= kGroundFloor) return;
    const FloorItems floorItems(*m_otb);
    for (int y = area.top(); y <= area.bottom(); ++y)
        for (int x = area.left(); x <= area.right(); ++x) {
            const QPoint tile(x, y);
            const Ground &ground = groundAt(tile);
            if (!ground.exists || ground.wall) continue;
            int neighbours = 0;
            bool border = ground.border;
            for (const QPoint &step : {QPoint(0, -1), QPoint(-1, 0), QPoint(1, 0), QPoint(0, 1)}) {
                const Ground &next = groundAt(tile + step);
                neighbours += next.exists;
                border |= !next.exists && next.border;
            }
            if (neighbours <= 1 && border && !floorItems.tileFlags(tileAt(x, y, z)))
                access.spikes.append({z, QRect(tile, QSize(1, 1)), tile, 1});
        }
}

MapView::AiAccess MapView::checkAiAccess(
    const QPoint &start, int z, const QRect &area, const QPoint &goal, int goalZ) const
{
    AiAccess access;
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    if (!m_otbm || !m_otb || !m_dat) return access;

    const AiTiles tileAt = aiTiles(true);
    const FloorItems floorItems(*m_otb);

    if (!area.contains(start) || !isAiWalkable(tileAt(start.x(), start.y(), z))) {
        access.startBlocked = true;
        return access;
    }

    QHash<quint64, int> reached{{selKey(start.x(), start.y(), z), 0}};
    int steps = 0;
    QQueue<FloorItems::Position> open;
    open.enqueue({start.x(), start.y(), z});
    const auto visit = [&](const FloorItems::Position &to) {
        const quint64 key = selKey(to.x, to.y, to.z);
        if (!area.contains(to.x, to.y) || reached.contains(key)) return;
        const OtbmTile *tile = tileAt(to.x, to.y, to.z);
        const bool moves = floorItems.tileFlags(tile) != 0;
        if (!moves && !isAiWalkable(tile)) return;
        reached.insert(key, steps + 1);
        open.enqueue(to);
    };
    while (!open.isEmpty()) {
        const FloorItems::Position from = open.dequeue();
        steps = reached.value(selKey(from.x, from.y, from.z));
        const auto to = floorItems.destination(tileAt, from, true);
        if (to) {
            const OtbmTile *landing = tileAt(to->x, to->y, to->z);
            const bool blocked = !isAiWalkable(landing) && !floorItems.tileFlags(landing);
            access.links.append({QPoint(from.x, from.y), QPoint(to->x, to->y), from.z, to->z, blocked});
            if (!blocked) visit(*to);
            // Stairs and holes take whoever steps on them; ladders have to be used.
            if (floorItems.tileFlags(tileAt(from.x, from.y, from.z))) continue;
        }
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                if (dx || dy) visit({from.x + dx, from.y + dy, from.z});
    }
    for (auto tile = reached.cbegin(); tile != reached.cend(); ++tile) ++access.reached[selZ(tile.key())];
    if (goalZ >= 0) access.stepsToGoal = reached.value(selKey(goal.x(), goal.y(), goalZ), -1);

    const auto largestFirst
        = [](const AiAccess::Region &a, const AiAccess::Region &b) { return a.tiles > b.tiles; };

    QSet<quint64> onFoot{selKey(start.x(), start.y(), z)};
    QQueue<QPoint> steppable;
    steppable.enqueue(start);
    while (!steppable.isEmpty()) {
        const QPoint from = steppable.dequeue();
        if (floorItems.tileFlags(tileAt(from.x(), from.y(), z))) continue;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                const quint64 key = selKey(from.x() + dx, from.y() + dy, z);
                if (!reached.contains(key) || onFoot.contains(key)) continue;
                onFoot.insert(key);
                steppable.enqueue(from + QPoint(dx, dy));
            }
    }
    access.detours = touchingGroups(area, z, [&](const QPoint &tile) {
        const quint64 key = selKey(tile.x(), tile.y(), z);
        return reached.contains(key) && !onFoot.contains(key);
    });
    std::sort(access.detours.begin(), access.detours.end(), largestFirst);

    const auto isBare = [&](int x, int y, int tileZ) {
        if (!reached.contains(selKey(x, y, tileZ))) return false;
        const BrushStore *store = m_brushController.store();
        const OtbmTile *tile = tileAt(x, y, tileZ);
        return std::all_of(tile->items.begin(), tile->items.end(), [&](const OtbmMapItem &item) {
            return itemCategory(item.server_id) == 0 || (store && store->isManagedBorderItem(item.server_id));
        });
    };
    for (int tileZ = 0; tileZ < 16; ++tileZ) {
        access.unreached += touchingGroups(area, tileZ, [&](const QPoint &tile) {
            return !reached.contains(selKey(tile.x(), tile.y(), tileZ))
                && isAiWalkable(tileAt(tile.x(), tile.y(), tileZ));
        });
        checkAiEdges(tileAt, area, tileZ, access);
        if (!access.reached.contains(tileZ)) continue;

        // The side of the largest bare square that ends at each tile, from its western and northern neighbours.
        QSet<quint64> used;
        for (int found = 0; found < kMaxBareSquares; ++found) {
            std::vector<int> sides(static_cast<size_t>(area.width() + 1) * (area.height() + 1), 0);
            const auto sideAt = [&](int column, int row) -> int & {
                return sides[static_cast<size_t>(row) * (area.width() + 1) + column];
            };
            int best = 0;
            QPoint corner;
            for (int row = 1; row <= area.height(); ++row)
                for (int column = 1; column <= area.width(); ++column) {
                    const int x = area.left() + column - 1, y = area.top() + row - 1;
                    if (used.contains(selKey(x, y, tileZ)) || !isBare(x, y, tileZ)) continue;
                    const int side = 1
                        + std::min(
                            {sideAt(column - 1, row), sideAt(column, row - 1), sideAt(column - 1, row - 1)});
                    sideAt(column, row) = side;
                    if (side <= best) continue;
                    best = side;
                    corner = QPoint(x, y);
                }
            if (best < kMinimumBareSide) break;
            const QRect square(corner - QPoint(best - 1, best - 1), QSize(best, best));
            access.bare.append({tileZ, square, square.center(), best * best});
            for (int y = square.top(); y <= square.bottom(); ++y)
                for (int x = square.left(); x <= square.right(); ++x) used.insert(selKey(x, y, tileZ));
        }

        if (tileZ <= kGroundFloor) continue;
        const std::vector<uint32_t> cells = aiLight(area, tileZ, tileZ, gray(0), tileAt);
        for (int y = area.top(); y <= area.bottom(); ++y)
            for (int x = area.left(); x <= area.right(); ++x) {
                const uint32_t cell
                    = cells[static_cast<size_t>(y - area.top()) * area.width() + (x - area.left())];
                const uint32_t brightest = std::max({cell & 255, cell >> 8 & 255, cell >> 16 & 255});
                if (brightest < kMinimumLight && reached.contains(selKey(x, y, tileZ))) ++access.dark[tileZ];
            }
    }
    std::sort(access.unreached.begin(), access.unreached.end(), largestFirst);
    std::sort(access.straight.begin(), access.straight.end(), largestFirst);
    std::sort(access.cutOff.begin(), access.cutOff.end(), largestFirst);
    std::sort(access.narrow.begin(), access.narrow.end(), largestFirst);
    return access;
}
