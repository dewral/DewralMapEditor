#include "aioperation.h"
#include "aishape.h"

#include <QJsonObject>
#include <QMap>
#include <QRect>
#include <QStringList>
#include <cmath>

namespace {
constexpr int kLastCoordinate = 65535;
constexpr int kMaxSide = 256;
constexpr int kMaxPathPoints = 100;
constexpr int kMaxPathWidth = 40;
constexpr int kDefaultRoughness = 40;
constexpr int kMaxInset = 10;
constexpr int kMaxRampLanes = 4;

bool wholeNumber(const QJsonValue &value, int minimum, int maximum, int &result)
{
    const double number = value.toDouble(-1);
    if (!value.isDouble() || number < minimum || number > maximum || number != std::floor(number))
        return false;
    result = static_cast<int>(number);
    return true;
}

/** Reads one coordinate, which may be negative while the origin is not added yet. */
bool coordinate(const QJsonValue &value, int &result)
{
    return wholeNumber(value, -kLastCoordinate, kLastCoordinate, result);
}

bool onMap(const QPoint &cell)
{
    return cell.x() >= 0 && cell.x() <= kLastCoordinate && cell.y() >= 0 && cell.y() <= kLastCoordinate;
}

QStringList readNames(const QJsonValue &value)
{
    QStringList names;
    if (value.isString()) names.append(value.toString());
    const QJsonArray list = value.toArray();
    for (const QJsonValue &name : list) names.append(name.toString());
    return names;
}

QString readPosition(const QJsonObject &source, int &x, int &y, int &z)
{
    if (!coordinate(source.value(QStringLiteral("x")), x) || !coordinate(source.value(QStringLiteral("y")), y)
        || !wholeNumber(source.value(QStringLiteral("z")), 0, 15, z))
        return QStringLiteral("x, y and z must be whole map coordinates");
    return {};
}

QString readPath(const QJsonObject &source, int roughness, quint32 seed, AiOperation &operation)
{
    const QJsonArray given = source.value(QStringLiteral("points")).toArray();
    int width = 2;
    if (given.size() < 2 || given.size() > kMaxPathPoints)
        return QStringLiteral("a path needs from 2 to %1 points as [x, y]").arg(kMaxPathPoints);
    if (!wholeNumber(source.value(QStringLiteral("z")), 0, 15, operation.z))
        return QStringLiteral("z must be a floor from 0 to 15");
    if (source.contains(QStringLiteral("width"))
        && !wholeNumber(source.value(QStringLiteral("width")), 1, kMaxPathWidth, width))
        return QStringLiteral("the width of a path must be from 1 to %1").arg(kMaxPathWidth);
    QVector<QPoint> points;
    QRect bounds;
    for (const QJsonValue &value : given) {
        int x = 0, y = 0;
        const QJsonArray point = value.toArray();
        if (point.size() != 2 || !coordinate(point.at(0), x) || !coordinate(point.at(1), y))
            return QStringLiteral("points must be pairs of map coordinates [x, y]");
        points.append(QPoint(x, y));
        bounds |= QRect(x, y, 1, 1);
    }
    if (bounds.width() > kMaxSide || bounds.height() > kMaxSide)
        return QStringLiteral("a path can span at most %1 tiles").arg(kMaxSide);
    operation.cells = AiShape::path(points, width, roughness, seed);
    return {};
}

QString readArea(const QJsonObject &source, quint32 seed, AiOperation &operation)
{
    const QString shape = source.value(QStringLiteral("shape")).toString(QStringLiteral("rectangle"));
    int roughness = kDefaultRoughness;
    if (source.contains(QStringLiteral("roughness"))
        && !wholeNumber(source.value(QStringLiteral("roughness")), 0, 100, roughness))
        return QStringLiteral("roughness must be from 0 to 100");
    if (shape == QLatin1String("path")) return readPath(source, roughness, seed, operation);
    if (shape != QLatin1String("rectangle") && shape != QLatin1String("blob"))
        return QStringLiteral("shape must be rectangle, blob or path");

    int x = 0, y = 0, width = 1, height = 1;
    const QString error = readPosition(source, x, y, operation.z);
    if (!error.isEmpty()) return error;
    if ((source.contains(QStringLiteral("width"))
            && !wholeNumber(source.value(QStringLiteral("width")), 1, kMaxSide, width))
        || (source.contains(QStringLiteral("height"))
            && !wholeNumber(source.value(QStringLiteral("height")), 1, kMaxSide, height)))
        return QStringLiteral("width and height must be from 1 to %1").arg(kMaxSide);
    const QRect area(x, y, width, height);
    if (shape == QLatin1String("blob")) {
        operation.cells = AiShape::blob(area, roughness, seed);
        return {};
    }
    const bool outline = source.value(QStringLiteral("outline")).toBool();
    for (int row = area.top(); row <= area.bottom(); ++row)
        for (int column = area.left(); column <= area.right(); ++column)
            if (!outline || row == area.top() || row == area.bottom() || column == area.left()
                || column == area.right())
                operation.cells.append(QPoint(column, row));
    return {};
}

/** Reads what an operation does, without the tiles it concerns. */
QString readChange(const QJsonObject &source, AiOperation &operation)
{
    static const QStringList clearing{QStringLiteral("clear_items"), QStringLiteral("clear_tile")};
    static const QStringList itemTypes{
        QStringLiteral("set_ground"), QStringLiteral("add_item"), QStringLiteral("remove_item")};
    static const QStringList brushTypes{QStringLiteral("add_wall"), QStringLiteral("add_carpet"),
        QStringLiteral("add_table"), QStringLiteral("add_doodad")};
    static const QStringList doors{QStringLiteral("normal"), QStringLiteral("locked"),
        QStringLiteral("quest"), QStringLiteral("magic"), QStringLiteral("window"),
        QStringLiteral("hatch_window"), QStringLiteral("archway")};

    static const QStringList directions{
        QStringLiteral("north"), QStringLiteral("east"), QStringLiteral("south"), QStringLiteral("west")};

    operation.type = source.value(QStringLiteral("type")).toString();
    operation.borders = source.value(QStringLiteral("borders")).toBool(true);
    operation.keepClear = source.value(QStringLiteral("keep_clear")).toBool();
    if (source.contains(QStringLiteral("chance"))
        && !wholeNumber(source.value(QStringLiteral("chance")), 1, 100, operation.chance))
        return QStringLiteral("chance must be from 1 to 100");
    operation.groves = source.value(QStringLiteral("groves")).toBool();
    operation.on = readNames(source.value(QStringLiteral("on")));
    operation.above = readNames(source.value(QStringLiteral("above")));
    if (source.contains(QStringLiteral("inset"))) {
        if (!wholeNumber(source.value(QStringLiteral("inset")), 0, kMaxInset, operation.inset))
            return QStringLiteral("inset must be from 0 to %1").arg(kMaxInset);
        if (operation.on.isEmpty() && operation.above.isEmpty())
            return QStringLiteral(
                "inset needs on or above, to know which ground to keep away from the edge of");
    }
    if (clearing.contains(operation.type)) return {};

    operation.brush = source.value(QStringLiteral("brush")).toString();
    if (brushTypes.contains(operation.type)) {
        if (operation.brush.isEmpty()) return QStringLiteral("%1 needs a brush name").arg(operation.type);
        if (source.contains(QStringLiteral("variant"))
            && !wholeNumber(source.value(QStringLiteral("variant")), 0, 9999, operation.variant))
            return QStringLiteral("variant must be a number from view_items");
        return {};
    }
    if (operation.type == QLatin1String("add_door")) {
        operation.door = source.value(QStringLiteral("door")).toString(QStringLiteral("normal"));
        operation.open = source.value(QStringLiteral("open")).toBool();
        if (!doors.contains(operation.door))
            return QStringLiteral("door must be one of %1").arg(doors.join(QStringLiteral(", ")));
        return {};
    }
    if (operation.type == QLatin1String("add_ramp")) {
        operation.direction = source.value(QStringLiteral("direction")).toString();
        if (!operation.direction.isEmpty() && !directions.contains(operation.direction))
            return QStringLiteral("direction must be one of %1").arg(directions.join(QStringLiteral(", ")));
        if (source.contains(QStringLiteral("lanes"))
            && !wholeNumber(source.value(QStringLiteral("lanes")), 1, kMaxRampLanes, operation.lanes))
            return QStringLiteral("lanes must be from 1 to %1").arg(kMaxRampLanes);
        if (operation.brush.isEmpty()) operation.brush = QStringLiteral("ramp");
        return {};
    }
    if (!itemTypes.contains(operation.type)) return QStringLiteral("unknown type \"%1\"").arg(operation.type);
    if (!operation.brush.isEmpty())
        return operation.type == QLatin1String("set_ground")
            ? QString()
            : QStringLiteral("%1 takes item_id, not brush").arg(operation.type);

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

QString readPlan(const QJsonObject &source, QVector<AiOperation> &operations)
{
    int x = 0, y = 0, z = 0;
    const QString error = readPosition(source, x, y, z);
    if (!error.isEmpty()) return error;
    const QJsonArray rows = source.value(QStringLiteral("rows")).toArray();
    const QJsonObject legend = source.value(QStringLiteral("legend")).toObject();
    if (rows.isEmpty() || rows.size() > kMaxSide || legend.isEmpty())
        return QStringLiteral("a plan needs from 1 to %1 rows and a legend").arg(kMaxSide);

    QMap<QChar, QVector<QPoint>> cells;
    for (int row = 0; row < rows.size(); ++row) {
        const QString text = rows.at(row).toString();
        if (text.size() > kMaxSide)
            return QStringLiteral("row %1 of the plan is longer than %2").arg(row + 1).arg(kMaxSide);
        for (int column = 0; column < text.size(); ++column) {
            const QChar symbol = text.at(column);
            if (legend.contains(symbol))
                cells[symbol].append(QPoint(x + column, y + row));
            else if (symbol != QLatin1Char('.') && symbol != QLatin1Char(' '))
                return QStringLiteral("\"%1\" in row %2 of the plan is not in the legend")
                    .arg(symbol)
                    .arg(row + 1);
        }
    }
    for (auto entry = legend.begin(); entry != legend.end(); ++entry) {
        if (entry.key().size() != 1)
            return QStringLiteral("legend entry \"%1\" must be one character").arg(entry.key());
        const QJsonArray changes = entry->isArray() ? entry->toArray() : QJsonArray{entry.value()};
        for (const QJsonValue &change : changes) {
            AiOperation operation;
            const QString changeError = readChange(change.toObject(), operation);
            if (!changeError.isEmpty())
                return QStringLiteral("legend entry \"%1\": %2").arg(entry.key(), changeError);
            operation.z = z;
            operation.borders &= source.value(QStringLiteral("borders")).toBool(true);
            operation.cells = cells.value(entry.key().front());
            operations.append(std::move(operation));
        }
    }
    return {};
}

/** Reads single items as [id, x, y], which is much shorter than an operation for each piece of furniture. */
QString readItems(const QJsonObject &source, QVector<AiOperation> &operations)
{
    int z = 0;
    const QJsonArray items = source.value(QStringLiteral("items")).toArray();
    if (!wholeNumber(source.value(QStringLiteral("z")), 0, 15, z))
        return QStringLiteral("z must be a floor from 0 to 15");
    if (items.isEmpty() || items.size() > AiOperation::kMaxOperations)
        return QStringLiteral("add_items needs from 1 to %1 items as [id, x, y]")
            .arg(AiOperation::kMaxOperations);
    for (const QJsonValue &value : items) {
        const QJsonArray item = value.toArray();
        int id = 0, x = 0, y = 0;
        if (item.size() != 3 || !wholeNumber(item.at(0), 1, 65535, id) || !coordinate(item.at(1), x)
            || !coordinate(item.at(2), y))
            return QStringLiteral("each entry of items must be [id, x, y] in whole numbers");
        AiOperation operation;
        operation.type = QStringLiteral("add_item");
        operation.listed = true;
        operation.borders = source.value(QStringLiteral("borders")).toBool(true);
        operation.z = z;
        operation.itemIds.append(static_cast<quint16>(id));
        operation.chances.append(1);
        operation.cells.append(QPoint(x, y));
        operations.append(std::move(operation));
    }
    return {};
}
}

QString AiOperation::readAll(
    const QJsonArray &source, QVector<AiOperation> &operations, quint32 seed, const QPoint &origin)
{
    if (source.isEmpty() || source.size() > kMaxOperations)
        return QStringLiteral("Send from 1 to %1 operations.").arg(kMaxOperations);
    qsizetype cells = 0;
    for (int index = 0; index < source.size(); ++index) {
        const QJsonObject object = source.at(index).toObject();
        const qsizetype first = operations.size();
        QString error;
        if (object.value(QStringLiteral("type")).toString() == QLatin1String("plan")) {
            error = readPlan(object, operations);
        } else if (object.value(QStringLiteral("type")).toString() == QLatin1String("add_items")) {
            error = readItems(object, operations);
        } else {
            AiOperation operation;
            error = readChange(object, operation);
            if (error.isEmpty()) error = readArea(object, seed + static_cast<quint32>(index), operation);
            operations.append(std::move(operation));
        }
        for (qsizetype i = first; i < operations.size(); ++i) {
            cells += operations.at(i).cells.size();
            for (QPoint &cell : operations[i].cells) {
                cell += origin;
                if (error.isEmpty() && !onMap(cell))
                    error = QStringLiteral("%1, %2 is outside the map").arg(cell.x()).arg(cell.y());
            }
        }
        if (error.isEmpty() && cells > kMaxCells)
            error = QStringLiteral("the operations cover too many tiles, send them in parts");
        if (!error.isEmpty())
            return QStringLiteral("Operation %1: %2. Nothing was proposed.").arg(index + 1).arg(error);
    }
    return {};
}
