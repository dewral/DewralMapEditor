#include "aimaptools.h"
#include "brushstore.h"
#include "mapview.h"
#include "mcpprotocol.h"

#include <QBuffer>
#include <QJsonArray>
#include <QMap>
#include <QPainter>
#include <algorithm>
#include <numeric>

namespace {
constexpr int kMaxListedBrushes = 150;
constexpr int kMaxListedItems = 60;
constexpr int kMaxPictureSide = 1024;
constexpr int kMaxPictureBytes = 700 * 1024;
constexpr int kLabelStep = 5;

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
        texts.append(QStringLiteral("%1=%2").arg(sides.isEmpty() ? QStringLiteral("alone") : sides).arg(id));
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

QJsonObject AiMapTools::readArea(const MapView &view, const QRect &area, int z)
{
    QMap<int, QString> names;
    QStringList rows, protectedTiles;
    int tileCount = 0;
    for (int y = area.top(); y <= area.bottom(); ++y) {
        QStringList cells;
        for (int x = area.left(); x <= area.right(); ++x) {
            const OtbmTile *tile = view.otbm()->tileAt(x, y, z);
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

    if (matches == 0) return Mcp::textResult(QStringLiteral("No brush matches. Try find_items instead."));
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
                  "neighbouring walls they join, such as WE for a wall running west to east. Carpet pieces "
                  "are named by the side where the carpet continues: n is its south edge, cnw its "
                  "south-east corner, dnw a full tile whose only gap is to the south-east, center the "
                  "middle. Table pieces are named by their place: west is the west end."));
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
        if (view.otb()->isUnpassableForServerId(serverId)) line += QStringLiteral(" [blocks walking]");
        lines.append(line);
    }
    if (lines.isEmpty()) return Mcp::textResult(QStringLiteral("No item matches."));
    if (results.size() > kMaxListedItems)
        lines.append(QStringLiteral("Shown the first %1 items. Use a longer name.").arg(kMaxListedItems));
    return Mcp::textResult(lines.join(QLatin1Char('\n')));
}

QJsonObject AiMapTools::pictureResult(const QImage &picture, const QRect &area, int z, const QString &caption)
{
    const QSize margin(44, 18);
    int tilePixels = std::min(32, kMaxPictureSide / std::max(area.width(), area.height()));
    QByteArray png;
    do {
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
        png.clear();
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        labelled.save(&buffer, "PNG");
        tilePixels /= 2;
    } while (png.size() > kMaxPictureBytes && tilePixels >= 4);

    QJsonObject result = Mcp::textResult(QStringLiteral("%1 x=%2..%3 y=%4..%5 z=%6. Labels mark the west and "
                                                        "north edge of every fifth tile.")
                                             .arg(caption)
                                             .arg(area.left())
                                             .arg(area.right())
                                             .arg(area.top())
                                             .arg(area.bottom())
                                             .arg(z));
    QJsonArray content = result.value(QStringLiteral("content")).toArray();
    content.append(QJsonObject{{QStringLiteral("type"), QStringLiteral("image")},
        {QStringLiteral("data"), QString::fromLatin1(png.toBase64())},
        {QStringLiteral("mimeType"), QStringLiteral("image/png")}});
    result.insert(QStringLiteral("content"), content);
    return result;
}
