#include "aimaptools.h"
#include "brushstore.h"
#include "flooritems.h"
#include "mcpprotocol.h"
#include "tilesetstore.h"

#include <QBuffer>
#include <QJsonArray>
#include <QMap>
#include <QPainter>
#include <algorithm>
#include <numeric>
#include <tuple>

namespace {
constexpr int kMaxListedBrushes = 150;
constexpr int kMaxListedItems = 60;
constexpr int kMaxPictureSide = 1024;
constexpr int kMaxPictureBytes = 700 * 1024;
constexpr int kLabelStep = 5;
constexpr int kSpritePixels = 32;
constexpr int kItemsPerPage = 120;
constexpr int kItemColumns = 12;
constexpr int kLabelPixels = 14;
constexpr int kMaxListedRegions = 15;
constexpr int kMaxListedLinks = 40;

QString itemText(const OtbmMapItem &item)
{
    const QString id = QString::number(item.server_id);
    return item.has_subtype_attribute ? QStringLiteral("%1:%2").arg(id).arg(item.count) : id;
}

bool inClient(const MapView &view, int serverId)
{
    return serverId > 0 && view.otb()->clientIdForServerId(serverId) > 0;
}

QString joinIds(const MapView &view, QVector<int> ids)
{
    std::sort(ids.begin(), ids.end());
    QStringList texts;
    for (int id : std::as_const(ids))
        if (inClient(view, id)) texts.append(QString::number(id));
    return texts.join(QLatin1Char(','));
}

QString groundBrushText(const MapView &view, const BrushStore &brushes, const QString &name)
{
    QVector<QPair<int, int>> items = brushes.groundBrushItems(name);
    items.removeIf([&](const QPair<int, int> &item) { return !inClient(view, item.first); });
    std::stable_sort(
        items.begin(), items.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
    const double total = std::accumulate(
        items.begin(), items.end(), 0.0, [](double sum, const auto &item) { return sum + item.second; });
    QStringList texts;
    for (const auto &[id, chance] : std::as_const(items)) {
        const int percent = total > 0 ? qRound(100 * chance / total) : 0;
        const QString share = chance > 0 && percent == 0 ? QStringLiteral("<1") : QString::number(percent);
        texts.append(QStringLiteral("%1=%2%").arg(id).arg(share));
    }
    return texts.join(QLatin1Char(' '));
}

QString pieceText(const MapView &view, const QString &side, const QVector<int> &ids)
{
    const QString text = joinIds(view, ids);
    return text.isEmpty() ? QString() : QStringLiteral("%1=%2").arg(side, text);
}

QString connectedBrushText(const MapView &view, const QMap<QString, QVector<int>> &pieces)
{
    QStringList texts;
    for (auto it = pieces.cbegin(); it != pieces.cend(); ++it)
        texts.append(pieceText(view, it.key(), it.value()));
    texts.removeAll(QString());
    return texts.join(QLatin1Char(' '));
}

/** Links of the same kind on neighbouring tiles, such as the slope along one side of a pyramid. */
struct LinkGroup {
    MapView::AiAccess::Link first, last;
    int links = 1;
};

/** Joins links into groups and puts single stairs before long slopes. */
QVector<LinkGroup> linkGroups(QVector<MapView::AiAccess::Link> links)
{
    std::sort(links.begin(), links.end(), [](const auto &a, const auto &b) {
        return std::tuple(a.fromZ, a.toZ, a.from.y(), a.from.x())
            < std::tuple(b.fromZ, b.toZ, b.from.y(), b.from.x());
    });
    QVector<LinkGroup> groups;
    for (const auto &link : std::as_const(links)) {
        const auto beside = std::find_if(groups.begin(), groups.end(), [&](const LinkGroup &group) {
            return group.last.fromZ == link.fromZ && group.last.toZ == link.toZ
                && group.last.blocked == link.blocked && (group.last.from - link.from).manhattanLength() <= 1;
        });
        if (beside == groups.end()) {
            groups.append({link, link});
        } else {
            beside->last = link;
            ++beside->links;
        }
    }
    std::stable_sort(groups.begin(), groups.end(),
        [](const LinkGroup &a, const LinkGroup &b) { return a.links < b.links; });
    return groups;
}

QImage itemImage(const MapView &view, int serverId)
{
    const int clientId = view.otb()->clientIdForServerId(serverId);
    const ClientItem *item
        = clientId > 0 ? view.dat()->itemByClientId(static_cast<uint16_t>(clientId)) : nullptr;
    return item ? view.spr()->itemPatternImage(*item, 0) : QImage();
}

bool blocksWalking(const MapView &view, int serverId)
{
    return view.otb()->isUnpassableForServerId(serverId)
        || view.otb()->isClientUnpassableForServerId(serverId);
}

/** Encodes a picture and appends it to a text result. Large pictures become JPEG to keep their scale. */
QJsonObject withPicture(const QString &text, const QImage &picture)
{
    QByteArray data;
    QString mimeType = QStringLiteral("image/png");
    const auto encode = [&](const char *format, int quality) {
        data.clear();
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        picture.save(&buffer, format, quality);
    };
    encode("PNG", -1);
    const QByteArray png = data;
    for (int quality = 90; data.size() > kMaxPictureBytes && quality >= 50; quality -= 20) {
        encode("JPG", quality);
        mimeType = QStringLiteral("image/jpeg");
    }
    if (data.isEmpty()) {
        data = png;
        mimeType = QStringLiteral("image/png");
    }
    QJsonObject result = Mcp::textResult(text);
    QJsonArray content = result.value(QStringLiteral("content")).toArray();
    content.append(QJsonObject{{QStringLiteral("type"), QStringLiteral("image")},
        {QStringLiteral("data"), QString::fromLatin1(data.toBase64())},
        {QStringLiteral("mimeType"), mimeType}});
    result.insert(QStringLiteral("content"), content);
    return result;
}

struct SheetCell {
    QString label;
    QImage image;
    bool highlighted = false;
};

QImage sheet(const QVector<SheetCell> &cells)
{
    QSize largest(kSpritePixels * 2, kSpritePixels * 2);
    for (const SheetCell &cell : cells) largest = largest.expandedTo(cell.image.size());
    const QSize cellSize(largest.width() + 8, largest.height() + kLabelPixels + 6);
    const int columns = std::clamp<int>(kMaxPictureSide / cellSize.width(), 1, kItemColumns);
    const int rows = (cells.size() + columns - 1) / columns;
    QImage result(columns * cellSize.width(), rows * cellSize.height(), QImage::Format_RGB32);
    result.fill(QColor(72, 72, 72));
    QPainter painter(&result);
    QFont font = painter.font();
    font.setPixelSize(12);
    painter.setFont(font);
    for (int i = 0; i < cells.size(); ++i) {
        const QRect frame(QPoint(i % columns * cellSize.width(), i / columns * cellSize.height()), cellSize);
        const SheetCell &cell = cells.at(i);
        painter.setPen(QColor(96, 96, 96));
        painter.drawRect(frame.adjusted(0, 0, -1, -1));
        painter.drawImage(frame.x() + 4, frame.y() + 3 + largest.height() - cell.image.height(), cell.image);
        painter.setPen(cell.highlighted ? QColor(255, 120, 110) : QColor(Qt::white));
        painter.drawText(frame.x() + 4, frame.bottom() - 4, cell.label);
    }
    return result;
}

/** One variant of a doodad brush, put together from its tiles. */
QImage doodadImage(const MapView &view, const QVector<BrushStore::DoodadTile> &tiles)
{
    // Pieces larger than a tile reach up and left of it.
    constexpr int kReach = 1;
    QRect area;
    for (const auto &tile : tiles) area |= QRect(tile.dx - kReach, tile.dy - kReach, 1 + kReach, 1 + kReach);
    QImage result(area.size() * kSpritePixels, QImage::Format_ARGB32_Premultiplied);
    result.fill(Qt::transparent);
    QPainter painter(&result);
    for (const auto &tile : tiles)
        for (int id : tile.items) {
            const QImage image = itemImage(view, id);
            const QPoint corner = (QPoint(tile.dx + 1, tile.dy + 1) - area.topLeft()) * kSpritePixels;
            painter.drawImage(corner - QPoint(image.width(), image.height()), image);
        }
    return result;
}

/** Lists items that lead to another floor, by the way they lead. */
QStringList stairsLines(const MapView &view)
{
    const FloorItems floorItems(*view.otb());
    const QVector<QPair<uint32_t, QString>> ways{
        {FloorItems::Down, QStringLiteral("down (holes, trapdoors, stairs down)")},
        {FloorItems::North, QStringLiteral("up to the north")},
        {FloorItems::East, QStringLiteral("up to the east")},
        {FloorItems::South, QStringLiteral("up to the south")},
        {FloorItems::West, QStringLiteral("up to the west")}};
    QStringList lines;
    for (const auto &[flag, text] : ways) {
        QStringList ids;
        for (int id = 1; id <= 65535; ++id)
            if (floorItems.stepFlags(id) & flag && inClient(view, id))
                ids.append(QString::number(id)
                    + (view.otb()->isClientGroundForServerId(id) ? QStringLiteral(" ground") : QString()));
        if (!ids.isEmpty())
            lines.append(QStringLiteral("stairs %1: %2").arg(text, ids.join(QStringLiteral(", "))));
    }
    QStringList ladders;
    for (int id = 1; id <= 65535; ++id)
        if (inClient(view, id) && floorItems.isLadder(id) && !floorItems.stepFlags(id))
            ladders.append(QString::number(id));
    if (!ladders.isEmpty()) lines.append(QStringLiteral("ladders up: ") + ladders.join(QStringLiteral(", ")));
    return lines;
}

/** Lists the border sets of a ground brush, in the piece order used by BrushStore. */
QString borderBrushText(const MapView &view, const BrushStore &brushes, const QString &name)
{
    static const QStringList sides{QString(), QStringLiteral("n"), QStringLiteral("e"), QStringLiteral("s"),
        QStringLiteral("w"), QStringLiteral("cnw"), QStringLiteral("cne"), QStringLiteral("csw"),
        QStringLiteral("cse"), QStringLiteral("dnw"), QStringLiteral("dne"), QStringLiteral("dse"),
        QStringLiteral("dsw")};
    QStringList sets;
    const QVariantList blocks = brushes.groundBrushEdit(name).value(QStringLiteral("borders")).toList();
    for (const QVariant &value : blocks) {
        const QVariantMap block = value.toMap();
        const QVariantList tiles = block.value(QStringLiteral("tiles")).toList();
        QStringList pieces;
        for (int i = 1; i < std::min(sides.size(), tiles.size()); ++i) {
            QVector<int> ids;
            const QVariantList variants = tiles.at(i).toList();
            for (const QVariant &variant : variants)
                ids.append(variant.toMap().value(QStringLiteral("id")).toInt());
            pieces.append(pieceText(view, sides.at(i), ids));
        }
        pieces.removeAll(QString());
        if (pieces.isEmpty()) continue;
        const QString other = block.value(QStringLiteral("to")).toString();
        const QString otherText = other.isEmpty() ? QStringLiteral("empty tiles")
            : other == QLatin1String("*")         ? QStringLiteral("any other ground")
                                                  : QStringLiteral("\"%1\"").arg(other);
        const bool outer = block.value(QStringLiteral("align")).toString() == QLatin1String("outer");
        sets.append((outer ? QStringLiteral("placed on %1 next to it: %2")
                           : QStringLiteral("placed on itself next to %1: %2"))
                        .arg(otherText, pieces.join(QLatin1Char(' '))));
    }
    return sets.join(QStringLiteral("; "));
}

/** Lists wall pieces by the neighbours they join, in the bit order used by BrushStore (N, W, E, S). */
QString wallBrushText(const MapView &view, const BrushStore &brushes, const QString &name)
{
    const QVariantList pieces = brushes.wallBrushEdit(name);
    QStringList texts;
    for (int mask = 0; mask < std::min<int>(16, pieces.size()); ++mask) {
        const int id = pieces.at(mask).toInt();
        if (!inClient(view, id)) continue;
        QString sides;
        if (mask & 1) sides += QLatin1Char('N');
        if (mask & 2) sides += QLatin1Char('W');
        if (mask & 4) sides += QLatin1Char('E');
        if (mask & 8) sides += QLatin1Char('S');
        const QStringList doors = brushes.doorTypesForWall(id);
        texts.append(QStringLiteral("%1=%2").arg(sides.isEmpty() ? QStringLiteral("alone") : sides).arg(id)
            + (doors.isEmpty() ? QString() : QStringLiteral("(%1)").arg(doors.join(QLatin1Char(',')))));
    }
    return texts.join(QLatin1Char(' '));
}
}

QString AiMapTools::areaFromArguments(
    const QJsonObject &arguments, int maximumSide, int maximumTiles, QRect &area, int &z)
{
    const auto number = [&](const char *name) { return arguments.value(QLatin1String(name)).toInt(-1); };
    const int x = number("x"), y = number("y"), width = number("width"), height = number("height");
    z = number("z");
    if (x < 0 || x > 65535 || y < 0 || y > 65535 || z < 0 || z > 15)
        return QStringLiteral("x and y must be map coordinates and z a floor from 0 to 15.");
    if (width < 1 || height < 1 || width > maximumSide || height > maximumSide
        || width * height > maximumTiles)
        return QStringLiteral("The area can be at most %1 tiles on a side and %2 tiles in total. "
                              "Read a large area in parts.")
            .arg(maximumSide)
            .arg(maximumTiles);
    area = QRect(x, y, width, height);
    return {};
}

QJsonObject AiMapTools::readArea(const MapView &view, const QRect &area, int z, bool withProposal)
{
    const MapView::AiTiles tileAt = view.aiTiles(withProposal);
    QMap<int, QString> names;
    QStringList rows, protectedTiles;
    int tileCount = 0;
    for (int y = area.top(); y <= area.bottom(); ++y) {
        QStringList cells;
        for (int x = area.left(); x <= area.right(); ++x) {
            const OtbmTile *tile = tileAt(x, y, z);
            if (!tile || tile->items.empty()) {
                cells.append(QStringLiteral("."));
            } else {
                ++tileCount;
                QStringList items;
                for (const OtbmMapItem &item : tile->items) {
                    items.append(itemText(item));
                    if (!names.contains(item.server_id))
                        names.insert(item.server_id, view.otb()->nameForServerId(item.server_id));
                }
                cells.append(items.join(QLatin1Char('+')));
            }
            if (tile && MapView::hasProtectedContent(*tile))
                protectedTiles.append(QStringLiteral("%1,%2").arg(x).arg(y));
        }
        rows.append(QStringLiteral("y=%1: %2").arg(y).arg(cells.join(QLatin1Char(' '))));
    }

    if (tileCount == 0) {
        return Mcp::textResult(QStringLiteral("The area x=%1..%2 y=%3..%4 z=%5 is empty.")
                                   .arg(area.left())
                                   .arg(area.right())
                                   .arg(area.top())
                                   .arg(area.bottom())
                                   .arg(z));
    }
    QStringList legend;
    for (auto it = names.cbegin(); it != names.cend(); ++it)
        legend.append(QStringLiteral("%1 %2").arg(it.key()).arg(
            it.value().isEmpty() ? QStringLiteral("(no name)") : it.value()));
    QStringList text{QStringLiteral("x=%1..%2 z=%3. Cells go west to east. Items in a cell go bottom to top, "
                                    "joined by +. A number after : is the stack size or fluid type. "
                                    "A dot is an empty tile.")
                         .arg(area.left())
                         .arg(area.right())
                         .arg(z)};
    text += rows;
    text.append(QStringLiteral("Items: ") + legend.join(QStringLiteral("; ")));
    if (!protectedTiles.isEmpty())
        text.append(QStringLiteral("Tiles with a house, spawn, zone or an item with its own attributes: ")
            + protectedTiles.join(QLatin1Char(' ')));
    return Mcp::textResult(text.join(QLatin1Char('\n')));
}

QJsonObject AiMapTools::listBrushes(
    const MapView &view, const BrushStore &brushes, const QString &kind, const QString &search)
{
    QStringList lines;
    int matches = 0;
    const auto add = [&](const QString &brushKind, const QStringList &names, auto describe) {
        if (!kind.isEmpty() && kind != brushKind) return;
        for (const QString &name : names) {
            if (!name.contains(search, Qt::CaseInsensitive)) continue;
            const QString items = describe(name);
            if (items.isEmpty() || ++matches > kMaxListedBrushes) continue;
            lines.append(QStringLiteral("%1 \"%2\": %3").arg(brushKind, name, items));
        }
    };
    add(QStringLiteral("ground"), brushes.groundBrushNames(),
        [&](const QString &name) { return groundBrushText(view, brushes, name); });
    add(QStringLiteral("wall"), brushes.wallBrushNames(),
        [&](const QString &name) { return wallBrushText(view, brushes, name); });
    add(QStringLiteral("doodad"), brushes.doodadBrushNames(),
        [&](const QString &name) { return joinIds(view, brushes.doodadItemIds(name)); });
    add(QStringLiteral("carpet"), brushes.carpetBrushNames(),
        [&](const QString &name) { return connectedBrushText(view, brushes.carpetBrushPieces(name)); });
    add(QStringLiteral("table"), brushes.tableBrushNames(),
        [&](const QString &name) { return connectedBrushText(view, brushes.tableBrushPieces(name)); });
    if (kind == QLatin1String("border"))
        add(kind, brushes.groundBrushNames(),
            [&](const QString &name) { return borderBrushText(view, brushes, name); });

    if (kind == QLatin1String("stairs")) {
        lines = stairsLines(view);
        if (lines.isEmpty())
            return Mcp::textResult(
                QStringLiteral("This client profile does not say which items are stairs."));
        lines.prepend(QStringLiteral(
            "A way up needs two tiles above each other: the stairs or ladder at x, y on floor z, and an item "
            "that leads down at the same x, y on floor z - 1. Stairs up to the north arrive at y - 1, to the "
            "south at y + 1, to the west at x - 1, to the east at x + 1; a ladder arrives at y + 1. The tile "
            "of arrival on floor z - 1 needs ground and nothing that blocks. Look at the items with view_items."));
        return Mcp::textResult(lines.join(QLatin1Char('\n')));
    }
    if (matches == 0) return Mcp::textResult(QStringLiteral("No brush matches. Try view_items instead."));
    if (matches > kMaxListedBrushes)
        lines.append(QStringLiteral("Shown %1 of %2 brushes. Narrow the list with kind or search.")
                         .arg(kMaxListedBrushes)
                         .arg(matches));
    lines.prepend(kind == QLatin1String("border")
            ? QStringLiteral(
                  "Border pieces are named by where the ground they border lies, seen from the tile that "
                  "holds the piece: n, e, s and w on one side, dnw and similar on two sides, cnw and similar "
                  "only at the corner.")
            : QStringLiteral(
                  "Percentages of ground items are their share in the brush. Wall pieces are listed by the "
                  "neighbouring walls they join, such as WE for a wall running west to east, with the doors "
                  "they take in brackets. Carpet pieces are named by the side where the carpet continues: n "
                  "is its south edge, cnw its south-east corner, dnw a full tile whose only gap is to the "
                  "south-east, center the middle. Table pieces are named by their place: west is the west "
                  "end."));
    return Mcp::textResult(lines.join(QLatin1Char('\n')));
}

QJsonObject AiMapTools::findItems(const MapView &view, const QJsonObject &arguments)
{
    const QString name = arguments.value(QStringLiteral("name")).toString().trimmed();
    const int id = arguments.value(QStringLiteral("item_id")).toInt();
    if (id <= 0 && name.size() < 2)
        return Mcp::textResult(QStringLiteral("Give a name of at least two letters or an item_id."), true);

    const QVariantMap query = id > 0
        ? QVariantMap{{QStringLiteral("mode"), QStringLiteral("server")}, {QStringLiteral("serverId"), id}}
        : QVariantMap{{QStringLiteral("mode"), QStringLiteral("name")}, {QStringLiteral("name"), name}};
    const QVariantList results = view.otb()->findItems(query).value(QStringLiteral("results")).toList();
    QStringList lines;
    for (const QVariant &value : results.mid(0, kMaxListedItems)) {
        const QVariantMap item = value.toMap();
        const int serverId = item.value(QStringLiteral("serverId")).toInt();
        QString line
            = QStringLiteral("%1 %2").arg(serverId).arg(item.value(QStringLiteral("name")).toString());
        if (view.otb()->isClientGroundForServerId(serverId)) line += QStringLiteral(" [ground]");
        if (blocksWalking(view, serverId)) line += QStringLiteral(" [blocks walking]");
        lines.append(line);
    }
    if (lines.isEmpty())
        return Mcp::textResult(QStringLiteral(
            "No item matches. Some client profiles have few names; use list_brushes and view_items instead."));
    if (results.size() > kMaxListedItems)
        lines.append(QStringLiteral("Shown the first %1 items. Use a longer name.").arg(kMaxListedItems));
    return Mcp::textResult(lines.join(QLatin1Char('\n')));
}

QJsonObject AiMapTools::viewItems(const MapView &view, const BrushStore &brushes,
    const TilesetStore *palettes, const QJsonObject &arguments)
{
    static const QStringList categories{QStringLiteral("raw"), QStringLiteral("doodad"),
        QStringLiteral("terrain"), QStringLiteral("item"), QStringLiteral("door"),
        QStringLiteral("collection")};
    const int page = std::max(1, arguments.value(QStringLiteral("page")).toInt(1));
    const QString brush = arguments.value(QStringLiteral("brush")).toString();
    const QString palette = arguments.value(QStringLiteral("palette")).toString();
    const QJsonArray given = arguments.value(QStringLiteral("item_ids")).toArray();
    QVector<SheetCell> cells;
    QString caption;

    if (!brush.isEmpty()) {
        const int variants = brushes.doodadVariantCount(brush);
        if (variants <= 0)
            return Mcp::textResult(QStringLiteral("There is no doodad brush \"%1\".").arg(brush), true);
        const int first = (page - 1) * kItemsPerPage;
        for (int i = first; i < std::min(variants, first + kItemsPerPage); ++i)
            cells.append(
                {QStringLiteral("v%1").arg(i), doodadImage(view, brushes.doodadVariantTiles(brush, i))});
        caption
            = QStringLiteral("Doodad \"%1\", %2 variants. The number after v is the variant for add_doodad.")
                  .arg(brush)
                  .arg(variants);
    } else {
        QVector<int> ids;
        for (const QJsonValue &value : given) ids.append(value.toInt());
        if (ids.isEmpty() && palettes) {
            QStringList names;
            for (const QString &category : categories) {
                const QStringList inCategory = palettes->namesFor(category);
                for (const QString &name : inCategory) {
                    const QString path = category + QLatin1Char('/') + name;
                    names.append(path);
                    if (path.compare(palette, Qt::CaseInsensitive) != 0) continue;
                    const QVariantList items = palettes->itemsFor(category, name);
                    for (const QVariant &item : items) ids.append(item.toInt());
                }
            }
            if (palette.isEmpty() || (ids.isEmpty() && !names.contains(palette, Qt::CaseInsensitive)))
                return Mcp::textResult(
                    QStringLiteral("Palettes: ") + names.join(QStringLiteral("; ")), !palette.isEmpty());
        }
        ids.removeIf([&](int id) { return !inClient(view, id); });
        const int pages = (ids.size() + kItemsPerPage - 1) / kItemsPerPage;
        for (int id : ids.mid((page - 1) * kItemsPerPage, kItemsPerPage))
            cells.append({QString::number(id)
                    + (view.otb()->isClientGroundForServerId(id) ? QStringLiteral(" g") : QString()),
                itemImage(view, id), blocksWalking(view, id)});
        caption = QStringLiteral("Items by server ID, page %1 of %2. A red number blocks walking, g is a "
                                 "ground item.")
                      .arg(page)
                      .arg(std::max(1, pages));
    }
    if (cells.isEmpty()) return Mcp::textResult(QStringLiteral("There are no items to show."), true);
    return withPicture(caption, sheet(cells));
}

QJsonObject AiMapTools::accessResult(const MapView::AiAccess &access, const QRect &area)
{
    if (access.startBlocked)
        return Mcp::textResult(
            QStringLiteral("Nobody can stand on the start tile. Give a free tile with ground in the area."),
            true);
    const auto areaText = [](const QRect &bounds) {
        return QStringLiteral("x=%1..%2 y=%3..%4")
            .arg(bounds.left())
            .arg(bounds.right())
            .arg(bounds.top())
            .arg(bounds.bottom());
    };
    QStringList lines, floors;
    for (auto it = access.reached.cbegin(); it != access.reached.cend(); ++it)
        floors.append(QStringLiteral("z=%1: %2 tiles").arg(it.key()).arg(it.value()));
    lines.append(QStringLiteral("Reached in %1 on foot: %2. Doors count as passable.")
                     .arg(areaText(area), floors.join(QStringLiteral(", "))));

    int blocked = 0;
    QStringList links;
    const QVector<LinkGroup> groups = linkGroups(access.links);
    for (const LinkGroup &group : groups) {
        blocked += group.first.blocked ? group.links : 0;
        if (!group.first.blocked && links.size() >= kMaxListedLinks) continue;
        links.append(
            QStringLiteral("%1,%2,%3 to %4,%5,%6%7%8")
                .arg(group.first.from.x())
                .arg(group.first.from.y())
                .arg(group.first.fromZ)
                .arg(group.first.to.x())
                .arg(group.first.to.y())
                .arg(group.first.toZ)
                .arg(group.links > 1 ? QStringLiteral(" (and %1 beside it)").arg(group.links - 1) : QString(),
                    group.first.blocked ? QStringLiteral(" BLOCKED") : QString()));
    }
    lines.append(QStringLiteral("Ways between floors: %1, blocked: %2. %3")
                     .arg(access.links.size())
                     .arg(blocked)
                     .arg(links.join(QStringLiteral("; "))));
    if (!access.detours.isEmpty())
        lines.append(
            QStringLiteral("Reached, but only over another floor, not on foot from the start. If an entrance "
                           "was meant to be open here, it is blocked:"));
    for (const auto &region : access.detours.mid(0, kMaxListedRegions))
        lines.append(QStringLiteral("- z=%1 %2: %3 tiles, for example %4,%5")
                         .arg(region.z)
                         .arg(areaText(region.bounds))
                         .arg(region.tiles)
                         .arg(region.tile.x())
                         .arg(region.tile.y()));

    if (access.unreached.isEmpty())
        lines.append(QStringLiteral("Every walkable tile in the area is reached."));
    else
        lines.append(QStringLiteral("Not reached: %1 groups of walkable tiles. This is fine for roofs and "
                                    "scenery, otherwise open a way.")
                         .arg(access.unreached.size()));
    for (const auto &region : access.unreached.mid(0, kMaxListedRegions))
        lines.append(QStringLiteral("- z=%1 %2: %3 tiles, for example %4,%5")
                         .arg(region.z)
                         .arg(areaText(region.bounds))
                         .arg(region.tiles)
                         .arg(region.tile.x())
                         .arg(region.tile.y()));
    if (!access.bare.isEmpty())
        lines.append(QStringLiteral("Largest squares of plain floor without any object:"));
    for (const auto &square : access.bare)
        lines.append(QStringLiteral("- z=%1 %2, %3 x %3")
                         .arg(square.z)
                         .arg(areaText(square.bounds))
                         .arg(square.bounds.width()));
    const auto listTiles = [&](const QVector<MapView::AiAccess::Region> &regions, const QString &heading) {
        if (!regions.isEmpty()) lines.append(heading);
        for (const auto &region : regions.mid(0, kMaxListedRegions))
            lines.append(QStringLiteral("- z=%1 %2: %3 tiles")
                             .arg(region.z)
                             .arg(areaText(region.bounds))
                             .arg(region.tiles));
    };
    listTiles(access.straight,
        QStringLiteral(
            "Longest straight borders between grounds. Bend them where they are nature, with small "
            "blobs of either ground; roads and floors may be straight:"));
    listTiles(access.cutOff,
        QStringLiteral(
            "Land that ends at nothing in a straight line. Unless the map goes on there later, let "
            "it end in rock or in a coast:"));
    listTiles(access.narrow,
        QStringLiteral("Strips of ground one tile wide, which the borders beside them cover. Widen paths and "
                       "beaches to two tiles or more; rows in a field may stay:"));
    if (!access.spikes.isEmpty()) {
        QStringList spikes;
        for (const auto &spike : access.spikes.mid(0, kMaxListedRegions))
            spikes.append(QStringLiteral("%1,%2,%3").arg(spike.tile.x()).arg(spike.tile.y()).arg(spike.z));
        lines.append(QStringLiteral("Single tiles that stick out of an edge and look like a mistake: %1")
                         .arg(spikes.join(QStringLiteral("; "))));
    }
    for (auto it = access.dark.cbegin(); it != access.dark.cend(); ++it)
        lines.append(QStringLiteral("Underground z=%1: %2 of %3 reached tiles have no light nearby.")
                         .arg(it.key())
                         .arg(it.value())
                         .arg(access.reached.value(it.key())));
    return Mcp::textResult(lines.join(QLatin1Char('\n')));
}

QJsonObject AiMapTools::pictureResult(const QImage &picture, const QRect &area, int z, const QString &caption)
{
    const QSize margin(44, 18);
    const int tilePixels = std::min(kSpritePixels, kMaxPictureSide / std::max(area.width(), area.height()));
    const QSize mapSize = area.size() * tilePixels;
    QImage labelled(mapSize + margin, QImage::Format_RGB32);
    labelled.fill(QColor(24, 24, 24));
    QPainter painter(&labelled);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(QRect(QPoint(margin.width(), margin.height()), mapSize), picture);
    painter.setPen(Qt::white);
    QFont font = painter.font();
    font.setPixelSize(12);
    painter.setFont(font);
    for (int x = area.left(); x <= area.right(); ++x) {
        if (x % kLabelStep) continue;
        const int left = margin.width() + (x - area.left()) * tilePixels;
        painter.drawLine(left, margin.height() - 4, left, margin.height() - 1);
        painter.drawText(left + 2, margin.height() - 5, QString::number(x));
    }
    for (int y = area.top(); y <= area.bottom(); ++y) {
        if (y % kLabelStep) continue;
        const int top = margin.height() + (y - area.top()) * tilePixels;
        painter.drawLine(margin.width() - 4, top, margin.width() - 1, top);
        painter.drawText(2, top + 11, QString::number(y));
    }
    painter.end();
    return withPicture(
        QStringLiteral("%1 x=%2..%3 y=%4..%5 z=%6, %7 pixels per tile. Labels mark the west and "
                       "north edge of every fifth tile.")
            .arg(caption)
            .arg(area.left())
            .arg(area.right())
            .arg(area.top())
            .arg(area.bottom())
            .arg(z)
            .arg(tilePixels),
        labelled);
}
