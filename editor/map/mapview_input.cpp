
#include "mapview.h"
#include "mapview_p.h"

#include <QPainter>
#include <QMouseEvent>
#include <QHoverEvent>
#include <QWheelEvent>
#include <QCursor>
#include <QKeyEvent>
#include <QKeySequence>
#include <QElapsedTimer>
#include <QTimer>
#include <QGuiApplication>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace {

bool pointOnSegment(double px, double py, const QPoint &a, const QPoint &b)
{
    const double ax = a.x() + 0.5;
    const double ay = a.y() + 0.5;
    const double bx = b.x() + 0.5;
    const double by = b.y() + 0.5;
    const double cross = (px - ax) * (by - ay) - (py - ay) * (bx - ax);
    if (std::abs(cross) > 1e-7) return false;
    return px >= std::min(ax, bx) - 1e-7 && px <= std::max(ax, bx) + 1e-7 && py >= std::min(ay, by) - 1e-7
        && py <= std::max(ay, by) + 1e-7;
}

bool pointInPolygon(double px, double py, const QVector<QPoint> &polygon)
{
    bool inside = false;
    for (qsizetype i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const QPoint &a = polygon[i];
        const QPoint &b = polygon[j];
        if (pointOnSegment(px, py, a, b)) return true;
        const double ay = a.y() + 0.5;
        const double by = b.y() + 0.5;
        const double ax = a.x() + 0.5;
        const double bx = b.x() + 0.5;
        if ((ay > py) != (by > py) && px < (bx - ax) * (py - ay) / (by - ay) + ax) inside = !inside;
    }
    return inside;
}

QVector<QPoint> rasterLine(const QPoint &from, const QPoint &to)
{
    QVector<QPoint> points;
    int x = from.x();
    int y = from.y();
    const int dx = std::abs(to.x() - x);
    const int sx = x < to.x() ? 1 : -1;
    const int dy = -std::abs(to.y() - y);
    const int sy = y < to.y() ? 1 : -1;
    int error = dx + dy;
    while (true) {
        points.push_back(QPoint(x, y));
        if (x == to.x() && y == to.y()) break;
        const int twice = error * 2;
        if (twice >= dy) {
            error += dy;
            x += sx;
        }
        if (twice <= dx) {
            error += dx;
            y += sy;
        }
    }
    return points;
}

} // namespace

MapView::SelectionHit MapView::pickSelection(const QPointF &position) const
{
    const QPoint clicked = tileAtScreen(position);
    if (!m_otbm) return {clicked};
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    if (!pixelPerfectSelection() || m_atlasService.image().isNull()) {
        const auto *tile = currentFloorTileAt(clicked.x(), clicked.y());
        return {clicked, -1,
            tile && (!tile->items.empty() || !tile->creature_name.isEmpty() || tile->spawn_radius > 0)};
    }
    const double scale = double(kSprite) / std::max(1, m_navigationController.tileSize());
    const int px = int(std::floor(m_navigationController.originX() * kSprite + position.x() * scale));
    const int py = int(std::floor(m_navigationController.originY() * kSprite + position.y() * scale));
    const auto &atlasSlots = m_atlasService.atlasSlots();
    const auto &image = m_atlasService.image();
    // Sprites extend left/up from their storage tile, including displaced items.
    for (int y = clicked.y() + 8; y >= clicked.y(); --y) {
        for (int x = clicked.x() + 8; x >= clicked.x(); --x) {
            if (x < 0 || x > 65535 || y < 0 || y > 65535) continue;
            const auto *tile = currentFloorTileAt(x, y);
            if (!tile) continue;
            std::vector<QuadRef> quads;
            appendItemQuads(tile, quads);
            for (auto q = quads.rbegin(); q != quads.rend(); ++q) {
                const int lx = px - q->worldX, ly = py - q->worldY;
                if (lx < 0 || lx >= kSprite || ly < 0 || ly >= kSprite) continue;
                if (q->atlasSlot < 0 || size_t(q->atlasSlot) >= atlasSlots.size()) continue;
                const QRect &slot = atlasSlots[size_t(q->atlasSlot)];
                if (qAlpha(image.pixel(slot.x() + lx, slot.y() + ly)) != 0)
                    return {QPoint(x, y), q->itemIndex, true};
            }
            if (QPoint(x, y) == clicked && m_showSpawns && tile->spawn_radius > 0) return {clicked, -3, true};
        }
    }
    return {clicked};
}

QPoint MapView::tileAtScreen(const QPointF &p) const
{
    const qreal ts = std::max(1, m_navigationController.tileSize());
    return QPoint(static_cast<int>(std::floor(m_navigationController.originX() + p.x() / ts)),
        static_cast<int>(std::floor(m_navigationController.originY() + p.y() / ts)));
}

double MapView::renderPointerVisualOffsetX() const
{
    if (m_navigationController.heldArrows().isEmpty() || m_hoverX < 0) return 0.0;
    const qreal tileSize = std::max(1, m_navigationController.tileSize());
    const qreal exactX = m_navigationController.originX() + m_navigationController.lastMouse().x() / tileSize;
    return (exactX - (static_cast<qreal>(m_hoverX) + 0.5)) * kSprite;
}

double MapView::renderPointerVisualOffsetY() const
{
    if (m_navigationController.heldArrows().isEmpty() || m_hoverY < 0) return 0.0;
    const qreal tileSize = std::max(1, m_navigationController.tileSize());
    const qreal exactY = m_navigationController.originY() + m_navigationController.lastMouse().y() / tileSize;
    return (exactY - (static_cast<qreal>(m_hoverY) + 0.5)) * kSprite;
}

const OtbmTile *MapView::currentFloorTileAt(int x, int y) const
{

    return m_otbm ? m_otbm->tileAt(x, y, m_navigationController.floor()) : nullptr;
}

void MapView::clearSelection()
{
    if (m_selectionController.selected().isEmpty() && m_selectionController.selectedBox.isNull()) return;
    m_selectionController.selected().clear();
    notifySelectionChanged();
    emit contentUpdated();
    update();
}

void MapView::applyRubberBand()
{
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    m_selectionController.selected() = m_selectionController.rubberBase();
    const int x0 = std::min(m_selectionController.anchorX(), m_selectionController.rubberX());
    const int x1 = std::max(m_selectionController.anchorX(), m_selectionController.rubberX());
    const int y0 = std::min(m_selectionController.anchorY(), m_selectionController.rubberY());
    const int y1 = std::max(m_selectionController.anchorY(), m_selectionController.rubberY());
    int zBottom = m_navigationController.floor();
    if (m_selectionController.floorMode() == 1)
        zBottom = 15;
    else if (m_selectionController.floorMode() == 2)
        zBottom = renderBottomFloor();

    if (m_otbm)
        for (int z = m_navigationController.floor(); z <= zBottom; ++z) {
            const int comp = m_selectionController.compensated() ? z - m_navigationController.floor() : 0;
            const qint64 minX = std::max<qint64>(0, qint64(x0) - comp);
            const qint64 maxX = std::min<qint64>(65535, qint64(x1) - comp);
            const qint64 minY = std::max<qint64>(0, qint64(y0) - comp);
            const qint64 maxY = std::min<qint64>(65535, qint64(y1) - comp);
            if (minX > maxX || minY > maxY) continue;
            m_otbm->forEachTileInRegion(
                int(minX), int(minY), int(maxX), int(maxY), z, [&](const OtbmTile &tile) {
                    m_selectionController.selected().insert(selKey(tile.x, tile.y, z));
                });
        }
    notifySelectionChanged(QRect(QPoint(x0, y0), QPoint(x1, y1)));
}

void MapView::appendLassoPoint(const QPoint &point)
{
    QVector<QPoint> &points = m_selectionController.lassoPoints();
    if (!points.isEmpty() && points.back() == point) return;
    if (points.size() >= 2) {
        const QPoint firstDirection = points.back() - points[points.size() - 2];
        const QPoint nextDirection = point - points.back();
        if (firstDirection.x() * nextDirection.y() == firstDirection.y() * nextDirection.x()
            && firstDirection.x() * nextDirection.x() + firstDirection.y() * nextDirection.y() >= 0) {
            points.back() = point;
            return;
        }
    }
    points.push_back(point);
}

void MapView::applyLassoSelection()
{
    const QVector<QPoint> points = m_selectionController.lassoPoints();
    QSet<quint64> candidates;
    if (!m_otbm || points.isEmpty()) return;

    int minX = points.front().x();
    int maxX = minX;
    int minY = points.front().y();
    int maxY = minY;
    for (const QPoint &point : points) {
        minX = std::min(minX, point.x());
        maxX = std::max(maxX, point.x());
        minY = std::min(minY, point.y());
        maxY = std::max(maxY, point.y());
    }
    constexpr qint64 maximumLassoArea = 1000000;
    const qint64 area = static_cast<qint64>(maxX - minX + 1) * static_cast<qint64>(maxY - minY + 1);
    if (area > maximumLassoArea) {
        emit operationWarning(QStringLiteral("Lasso area is too large (maximum 1,000,000 tiles)."));
        return;
    }

    int bottomFloor = m_navigationController.floor();
    if (m_selectionController.floorMode() == 1)
        bottomFloor = 15;
    else if (m_selectionController.floorMode() == 2)
        bottomFloor = renderBottomFloor();

    QSet<quint64> screenTiles;
    if (points.size() == 1) {
        screenTiles.insert(posKey(points.front().x(), points.front().y()));
    } else if (points.size() == 2) {
        for (const QPoint &point : rasterLine(points[0], points[1]))
            screenTiles.insert(posKey(point.x(), point.y()));
    } else {
        for (int y = minY; y <= maxY; ++y)
            for (int x = minX; x <= maxX; ++x)
                if (pointInPolygon(x + 0.5, y + 0.5, points)) screenTiles.insert(posKey(x, y));
    }

    for (int z = m_navigationController.floor(); z <= bottomFloor; ++z) {
        const int compensation = m_selectionController.compensated() ? z - m_navigationController.floor() : 0;
        for (quint64 screenKey : screenTiles) {
            const int x = static_cast<int>(screenKey >> 32) - compensation;
            const int y = static_cast<int>(screenKey & 0xffffffffu) - compensation;
            if (x < 0 || x > 65535 || y < 0 || y > 65535) continue;
            if (m_otbm->tileAt(x, y, z)) candidates.insert(selKey(x, y, z));
        }
    }

    m_selectionController.selected() = m_selectionController.lassoBase();
    if (m_selectionController.lassoOperation() == 2) {
        for (quint64 key : candidates) m_selectionController.selected().remove(key);
    } else {
        m_selectionController.selected().unite(candidates);
    }
    m_selectionController.wholeStack() = true;
    notifySelectionChanged();
}

void MapView::cancelLasso()
{
    if (!m_selectionController.lassoing() && m_selectionController.lassoPoints().isEmpty()) return;
    m_selectionController.lassoing() = false;
    m_selectionController.lassoPoints().clear();
    m_selectionController.lassoBase().clear();
    emit contentUpdated();
    update();
}

void MapView::updateHoverText()
{
    QString t;
    if (m_hoverX >= 0) {
        t = QStringLiteral("%1, %2, %3").arg(m_hoverX).arg(m_hoverY).arg(m_navigationController.floor());
        const OtbmTile *tile = currentFloorTileAt(m_hoverX, m_hoverY);
        if (tile && !tile->items.empty()) {
            const OtbmMapItem &top = tile->items.back();
            const QString name = m_otb ? m_otb->nameForServerId(top.server_id) : QString();
            t += QStringLiteral("  -  %1 item(s)").arg(static_cast<int>(tile->items.size()));
            t += name.isEmpty() ? QStringLiteral(" [id %1]").arg(top.server_id)
                                : QStringLiteral(": %1").arg(name);
        }
    }
    if (const auto *tile = currentFloorTileAt(m_hoverX, m_hoverY); tile && !tile->zone_ids.empty()) {
        QStringList ids;
        for (auto id : tile->zone_ids.values()) ids.append(QString::number(id));
        t += QStringLiteral("  ·  Zone ") + ids.join(QStringLiteral(", "));
    }
    if (t != m_hoverText) {
        m_hoverText = t;
        // Throttle QML binding and layout work while keeping the property current.
        if (!m_hoverEmitTimer->isActive()) m_hoverEmitTimer->start();
    }
}

void MapView::mousePressEvent(QMouseEvent *event)
{
    forceActiveFocus();
    m_pointerMovePending = false;
    m_navigationController.lastMouse() = event->position();

    if (event->button() == Qt::MiddleButton && event->modifiers().testFlag(Qt::ControlModifier)) {
        resetZoomAt(event->position().x(), event->position().y());
        event->accept();
        return;
    }

    // Space + left mouse is an alternative to middle-mouse panning. Handle
    // this before editing tools so a temporary pan cannot modify the map.
    if (event->button() == Qt::LeftButton && m_spacePanHeld) {
        m_navigationController.panning() = true;
        setCursor(Qt::ClosedHandCursor);
        if (m_hoverX != -1) {
            m_hoverX = m_hoverY = -1;
            updateHoverText();
        }
        event->accept();
        return;
    }

    if (m_generationPaintMode && m_generationInputBlocked
        && (event->button() == Qt::LeftButton || event->button() == Qt::RightButton)) {
        event->accept();
        return;
    }
    if (m_generationPaintMode == 5
        && (event->button() == Qt::LeftButton || event->button() == Qt::RightButton)) {
        const QPoint tile = tileAtScreen(event->position());
        m_generationDrawing = true;
        emit generationPrefabRequested(tile.x(), tile.y(), floor(), event->button() == Qt::RightButton);
        event->accept();
        return;
    }
    if (m_generationPaintMode && (event->button() == Qt::LeftButton || event->button() == Qt::RightButton)) {
        m_generationDrawing = true;
        m_generationErasing = event->button() == Qt::RightButton;
        m_generationLast = tileAtScreen(event->position());
        paintGenerationAt(m_generationLast, m_generationErasing);
        event->accept();
        return;
    }
    if (m_groundClusterStampActive
        && (event->button() == Qt::LeftButton || event->button() == Qt::RightButton)) {
        const QPoint tile = tileAtScreen(event->position());
        m_hoverX = tile.x();
        m_hoverY = tile.y();
        if (event->button() == Qt::LeftButton)
            commitGroundClusterStampAt(tile.x(), tile.y());
        else if (event->button() == Qt::RightButton)
            cancelGroundClusterStamp();
        event->accept();
        return;
    }

    if (m_pathBuilder.active()) {
        if (event->button() == Qt::LeftButton) {
            const QPoint tile = tileAtScreen(event->position());
            m_hoverX = tile.x();
            m_hoverY = tile.y();
            m_pathBuilder.begin(tile);
            refreshPathPreview();
        } else if (event->button() == Qt::RightButton) {
            cancelPathBuilder();
        }
        event->accept();
        return;
    }

    if (m_selectionController.pasting()) {
        if (event->button() == Qt::LeftButton) {
            const QPoint t = tileAtScreen(event->position());
            commitPasteAt(t.x(), t.y());
            cancelPasting();
            event->accept();
            return;
        } else if (event->button() == Qt::RightButton) {
            cancelPasting();
        } else {
            event->accept();
            return;
        }
    }

    if (m_selectionController.lassoing()) {
        if (event->button() == Qt::RightButton) cancelLasso();
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && m_editController.selectionMode()
        && m_selectionController.lassoMode()) {
        const bool subtract = (event->modifiers() & Qt::ControlModifier) != 0;
        const bool add = (event->modifiers() & Qt::ShiftModifier) != 0;
        m_selectionController.lassoOperation() = subtract ? 2 : (add ? 1 : 0);
        m_selectionController.lassoBase()
            = (subtract || add) ? m_selectionController.selected() : QSet<quint64>{};
        m_selectionController.lassoPoints().clear();
        appendLassoPoint(tileAtScreen(event->position()));
        m_selectionController.lassoing() = true;
        setCursor(Qt::CrossCursor);
        emit contentUpdated();
        update();
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && !m_editController.selectionMode()
        && (m_brushController.serverId() > 0 || m_editController.activeZone() != 0
            || m_editController.eraseMode() || m_brushController.optionalBorderBrush()
            || m_brushController.spawnBrush() || !m_brushController.creatureBrush().isEmpty()
            || m_brushController.houseBrush() > 0)) {

        m_brushController.beginStroke(
            m_editController.eraseMode() || (event->modifiers() & Qt::ControlModifier) != 0);
        const QPoint t = tileAtScreen(event->position());

        m_dragDraw = (event->modifiers() & Qt::ShiftModifier) != 0 && brushCanDrag();
        if (m_dragDraw) {
            m_dragStartX = t.x();
            m_dragStartY = t.y();
            m_hoverX = t.x();
            m_hoverY = t.y();
            emit contentUpdated();
            update();
            event->accept();
            return;
        }

        if (m_otbm) m_otbm->beginUndoGroup();
        paintAt(t.x(), t.y());
    } else if (event->button() == Qt::LeftButton) {

        m_itemController.contextTargetsItem() = true;
        const SelectionHit picked = pickSelection(event->position());
        const QPoint t
            = (event->modifiers() & Qt::ShiftModifier) ? tileAtScreen(event->position()) : picked.tile;
        const int tx = t.x(), ty = t.y();
        const quint64 k = selKey(tx, ty, m_navigationController.floor());
        const OtbmTile *tile = currentFloorTileAt(tx, ty);

        const bool onItem = picked.hit;
        const bool shift = event->modifiers() & Qt::ShiftModifier;
        const bool ctrl = event->modifiers() & Qt::ControlModifier;

        if (shift) {

            m_selectionController.wholeStack() = true;
            m_selectionController.anchorX() = m_selectionController.rubberX() = tx;
            m_selectionController.anchorY() = m_selectionController.rubberY() = ty;
            m_selectionController.selecting() = true;
            if (!ctrl) m_selectionController.selected().clear();
            m_selectionController.rubberBase() = m_selectionController.selected();
            applyRubberBand();
            emit contentUpdated();
            update();
        } else if (ctrl) {

            if (onItem) {
                m_selectionController.wholeStack() = false;
                if (m_selectionController.selected().contains(k))
                    m_selectionController.selected().remove(k);
                else {
                    m_selectionController.selected().insert(k);
                    if (picked.entity != -1) m_selectionController.entities.insert(k, picked.entity);
                }
                notifySelectionChanged();
                emit contentUpdated();
                update();
            }
        } else if (!onItem) {

            if (!m_selectionController.selected().isEmpty()) {
                m_selectionController.selected().clear();
                notifySelectionChanged();
                emit contentUpdated();
                update();
            }
        } else {

            if (!m_selectionController.selected().contains(k)
                || (!m_selectionController.wholeStack()
                    && m_selectionController.entity(k) != picked.entity)) {
                m_selectionController.selected().clear();
                m_selectionController.entities.clear();
                m_selectionController.selected().insert(k);
                if (picked.entity != -1) m_selectionController.entities.insert(k, picked.entity);
                m_selectionController.wholeStack() = false;
                notifySelectionChanged();
            }
            m_selectionController.moving() = true;
            m_selectionController.moveChanged() = false;
            const QPoint anchor = tileAtScreen(event->position());
            m_selectionController.moveSourceX() = anchor.x();
            m_selectionController.moveSourceY() = anchor.y();
            m_selectionController.moveSourceZ() = m_navigationController.floor();

            m_selectionController.moveServerId() = tile->items.empty() ? 0 : tile->items.back().server_id;
            emit contentUpdated();
            update();
        }
    } else if (event->button() == Qt::MiddleButton) {
        m_navigationController.panning() = true;

        if (m_hoverX != -1) {
            m_hoverX = m_hoverY = -1;
            updateHoverText();
        }
    } else if (event->button() == Qt::RightButton) {
        setSelectionMode(true);
        m_itemController.menuPending() = true;

        const auto picked = pickSelection(event->position());
        const QPoint t
            = event->modifiers().testFlag(Qt::ShiftModifier) ? tileAtScreen(event->position()) : picked.tile;
        if (m_itemController.contextX() != t.x() || m_itemController.contextY() != t.y())
            m_itemController.contextTargetsItem() = true;
        m_itemController.contextX() = t.x();
        m_itemController.contextY() = t.y();
        const OtbmTile *contextTile = picked.hit ? currentFloorTileAt(t.x(), t.y()) : nullptr;
        m_itemController.contextItemIndex() = picked.entity >= 0
            ? picked.entity
            : (contextTile && !contextTile->items.empty() ? int(contextTile->items.size()) - 1 : -1);
        if (picked.entity != -1) m_itemController.contextTargetsItem() = picked.entity >= 0;
        const quint64 k = selKey(t.x(), t.y(), m_navigationController.floor());
        if (event->modifiers() & Qt::ShiftModifier) {
            m_itemController.contextTargetsItem() = true;
            m_selectionController.wholeStack() = true;
            m_selectionController.anchorX() = m_selectionController.rubberX() = t.x();
            m_selectionController.anchorY() = m_selectionController.rubberY() = t.y();
            m_selectionController.selecting() = true;
            if (!(event->modifiers() & Qt::ControlModifier)) m_selectionController.selected().clear();
            m_selectionController.rubberBase() = m_selectionController.selected();
            applyRubberBand();
            emit contentUpdated();
            update();
        } else if (contextTile) {
            if (!m_selectionController.selected().contains(k)
                || (!m_selectionController.wholeStack()
                    && m_selectionController.entity(k) != picked.entity)) {
                m_selectionController.selected().clear();
                m_selectionController.entities.clear();
                m_selectionController.selected().insert(k);
                if (picked.entity != -1) m_selectionController.entities.insert(k, picked.entity);
                m_selectionController.wholeStack() = false;
                m_itemController.contextTargetsItem() = picked.entity != -1
                    ? picked.entity >= 0
                    : !(m_showSpawns && contextTile->spawn_radius > 0)
                        && !(m_showCreatures && !contextTile->creature_name.isEmpty());
                notifySelectionChanged();
                emit contentUpdated();
                update();
            }
        } else if (!m_selectionController.selected().isEmpty()) {
            m_selectionController.selected().clear();
            notifySelectionChanged();
            emit contentUpdated();
            update();
        }
    }
    event->accept();
}

void MapView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton
        || event->modifiers().testAnyFlags(Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier)
        || m_spacePanHeld || m_pathBuilder.active() || m_selectionController.pasting()
        || m_groundClusterStampActive || m_selectionController.lassoing()
        || (!m_editController.selectionMode()
            && (m_brushController.serverId() > 0 || m_editController.activeZone() != 0
                || m_editController.eraseMode() || m_brushController.optionalBorderBrush()
                || m_brushController.spawnBrush() || !m_brushController.creatureBrush().isEmpty()
                || m_brushController.houseBrush() > 0))) {
        event->ignore();
        return;
    }

    const auto picked = pickSelection(event->position());
    const QPoint position = picked.tile;
    const OtbmTile *tile = picked.hit ? currentFloorTileAt(position.x(), position.y()) : nullptr;
    if (!tile || (tile->items.empty() && tile->creature_name.isEmpty() && tile->spawn_radius <= 0)) {
        event->ignore();
        return;
    }

    m_itemController.setContext(position.x(), position.y(),
        picked.entity >= 0 ? picked.entity
                           : (tile->items.empty() ? -1 : static_cast<int>(tile->items.size()) - 1));
    m_itemController.contextTargetsItem() = picked.entity >= 0 || picked.entity == -1;
    emit propertiesRequested();
    event->accept();
}

void MapView::mouseMoveEvent(QMouseEvent *event)
{
    queuePointerMove(event->position(), false);
    event->accept();
}

void MapView::queuePointerMove(const QPointF &position, bool hoverOnly)
{
    m_pendingPointerPosition = position;
    m_pendingPointerHoverOnly = hoverOnly;
    if (m_pointerMovePending) return;
    m_pointerMovePending = true;
    // Wake an otherwise idle renderer. Further events before its next tick
    // overwrite only the pending position instead of scheduling more frames.
    emit contentUpdated();
}

bool MapView::advancePointerFrame()
{
    if (!m_pointerMovePending) return false;
    const QPointF position = m_pendingPointerPosition;
    const bool hoverOnly = m_pendingPointerHoverOnly;
    m_pointerMovePending = false;
    processPointerMove(position, hoverOnly);
    return true;
}

void MapView::processPointerMove(const QPointF &pos, bool hoverOnly)
{
    if (m_generationPaintMode == 5 && m_generationDrawing) {
        m_hoverX = tileAtScreen(pos).x();
        m_hoverY = tileAtScreen(pos).y();
        updateHoverText();
        return;
    }
    if (m_generationPaintMode && m_generationDrawing && !hoverOnly) {
        const QPoint tile = tileAtScreen(pos);
        paintGenerationAt(tile, m_generationErasing);
        m_hoverX = tile.x();
        m_hoverY = tile.y();
        updateHoverText();
        return;
    }
    if (m_pathBuilder.active() && m_pathBuilder.drawing()) {
        m_navigationController.lastMouse() = pos;
        const QPoint tile = tileAtScreen(pos);
        m_hoverX = tile.x();
        m_hoverY = tile.y();
        const bool changed = m_pathBuilder.append(tile);
        updateHoverText();
        if (changed) refreshPathPreview();
        return;
    }

    if (m_navigationController.panning()) {

        const QPointF delta = pos - m_navigationController.lastMouse();
        const qreal ts = std::max(1, m_navigationController.tileSize());
        m_navigationController.originX() -= delta.x() / ts;
        m_navigationController.originY() -= delta.y() / ts;
        m_navigationController.lastMouse() = pos;
        emit contentUpdated();
        update();
        return;
    }

    if (m_selectionController.lassoing()) {
        m_navigationController.lastMouse() = pos;
        const QPoint tile = tileAtScreen(pos);
        m_hoverX = tile.x();
        m_hoverY = tile.y();
        appendLassoPoint(tile);
        updateHoverText();
        emit contentUpdated();
        update();
        return;
    }

    m_navigationController.lastMouse() = pos;

    if (m_selectionController.moving()) {

        const QPoint t = tileAtScreen(pos);
        if (t.x() != m_selectionController.moveSourceX() || t.y() != m_selectionController.moveSourceY())
            m_selectionController.moveChanged() = true;
        if (t.x() != m_hoverX || t.y() != m_hoverY) {
            m_hoverX = t.x();
            m_hoverY = t.y();
            updateHoverText();
            emit contentUpdated();
            update();
        }
        return;
    }

    if (m_brushController.painting()) {
        const QPoint t = tileAtScreen(pos);

        if (!m_dragDraw) paintAt(t.x(), t.y());

        if (t.x() != m_hoverX || t.y() != m_hoverY) {
            m_hoverX = t.x();
            m_hoverY = t.y();
            updateHoverText();
            if (m_dragDraw) {
                emit contentUpdated();
                update();
            }
        }
        return;
    }

    if (m_selectionController.selecting()) {
        const QPoint t = tileAtScreen(pos);
        if (t.x() != m_selectionController.rubberX() || t.y() != m_selectionController.rubberY()) {
            m_selectionController.rubberX() = t.x();
            m_selectionController.rubberY() = t.y();
            applyRubberBand();
            emit contentUpdated();
            update();
        }
        return;
    }

    const QPoint h = tileAtScreen(pos);
    if (h.x() != m_hoverX || h.y() != m_hoverY) {
        m_hoverX = h.x();
        m_hoverY = h.y();
        if (m_groundClusterStampActive) refreshGroundClusterStampPreview();
        updateHoverText();
        const bool cursorVisual = m_brushController.serverId() > 0 || m_editController.activeZone() != 0
            || m_editController.eraseMode() || m_brushController.optionalBorderBrush()
            || m_brushController.spawnBrush() || !m_brushController.creatureBrush().isEmpty()
            || m_brushController.houseBrush() > 0 || m_brushController.houseExitMode()
            || !m_brushController.doodadBrush().isEmpty() || m_groundClusterStampActive;
        const bool redraw = hoverOnly
            ? (m_selectionController.pasting() || (!m_editController.selectionMode() && cursorVisual))
            : (!m_editController.selectionMode() || m_selectionController.pasting());
        if (redraw) {
            emit contentUpdated();
            update();
        }
    }
}

void MapView::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_generationPaintMode && m_generationInputBlocked && !m_generationDrawing
        && !m_navigationController.panning()
        && (event->button() == Qt::LeftButton || event->button() == Qt::RightButton)) {
        event->accept();
        return;
    }
    if (m_generationPaintMode == 5 && m_generationDrawing) {
        m_generationDrawing = false;
        m_pointerMovePending = false;
        emit generationStrokeFinished();
        event->accept();
        return;
    }
    if (m_generationDrawing && (event->button() == Qt::LeftButton || event->button() == Qt::RightButton)) {
        m_pointerMovePending = false;
        paintGenerationAt(tileAtScreen(event->position()), m_generationErasing);
        m_generationDrawing = false;
        emit generationStrokeFinished();
        event->accept();
        return;
    }
    if (event->button() == Qt::RightButton && m_itemController.menuPending()) {
        m_itemController.menuPending() = false;
        m_pointerMovePending = false;
        if (m_selectionController.selecting()) {
            processPointerMove(event->position(), false);
            const QPoint t = tileAtScreen(event->position());
            if ((event->modifiers() & Qt::ControlModifier) && t.x() == m_selectionController.anchorX()
                && t.y() == m_selectionController.anchorY()) {
                const quint64 key = selKey(t.x(), t.y(), m_navigationController.floor());
                if (m_selectionController.rubberBase().contains(key)) {
                    m_selectionController.selected().remove(key);
                    notifySelectionChanged();
                }
            }
            m_selectionController.selecting() = false;
            if (m_selectionController.selected().size() == 1) {
                const quint64 key = *m_selectionController.selected().constBegin();
                if (selZ(key) == m_navigationController.floor()) {
                    const OtbmTile *tile = currentFloorTileAt(selX(key), selY(key));
                    m_itemController.setContext(
                        selX(key), selY(key), tile ? static_cast<int>(tile->items.size()) - 1 : -1);
                }
            }
            emit contentUpdated();
            update();
        }
        emit contextMenuRequested(event->position().x(), event->position().y());
        event->accept();
        return;
    }
    m_pointerMovePending = false;
    processPointerMove(event->position(), false);
    if ((event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton)
        && m_navigationController.panning()) {
        m_navigationController.panning() = false;
        setCursor(m_spacePanHeld
                ? Qt::OpenHandCursor
                : (m_editController.selectionMode()
                          ? Qt::ArrowCursor
                          : (m_brushController.serverId() > 0 ? Qt::CrossCursor : Qt::ArrowCursor)));
    } else if (event->button() == Qt::LeftButton && m_selectionController.lassoing()) {
        appendLassoPoint(tileAtScreen(event->position()));
        applyLassoSelection();
        m_selectionController.lassoing() = false;
        m_selectionController.lassoPoints().clear();
        m_selectionController.lassoBase().clear();
        setCursor(Qt::CrossCursor);
        emit contentUpdated();
        update();
    } else if (event->button() == Qt::LeftButton && m_pathBuilder.active() && m_pathBuilder.drawing()) {
        m_pathBuilder.append(tileAtScreen(event->position()));
        m_pathBuilder.finish();
        refreshPathPreview();
    } else if (event->button() == Qt::LeftButton && m_brushController.painting()) {
        m_brushController.setPainting(false);
        if (m_dragDraw) {

            const QPoint t = tileAtScreen(event->position());
            drawDragRect(m_dragStartX, m_dragStartY, t.x(), t.y());
            m_dragDraw = false;
            emit contentUpdated();
            update();
        } else if (m_otbm) {
            m_otbm->endUndoGroup();
            emit contentUpdated();
            update();
        }
    } else if (event->button() == Qt::LeftButton && m_selectionController.moving()) {
        m_selectionController.moving() = false;
        const QPoint t = tileAtScreen(event->position());
        const int dx = t.x() - m_selectionController.moveSourceX();
        const int dy = t.y() - m_selectionController.moveSourceY();
        const int dz = m_navigationController.floor() - m_selectionController.moveSourceZ();
        if (m_selectionController.moveChanged() && (dx != 0 || dy != 0 || dz != 0)) moveSelection(dx, dy, dz);

        emit contentUpdated();
        update();
    } else if (event->button() == Qt::LeftButton && m_selectionController.selecting()) {
        m_selectionController.selecting() = false;
        emit contentUpdated();
        update();
    }
    event->accept();
}

void MapView::mouseUngrabEvent()
{
    m_itemController.menuPending() = false;
    // Always close an active stroke so focus loss cannot leave an undo group open.
    if (m_brushController.painting() && !m_dragDraw && m_otbm) m_otbm->endUndoGroup();

    m_brushController.setPainting(false);
    m_dragDraw = false;
    m_selectionController.moving() = false;
    m_selectionController.moveChanged() = false;
    m_selectionController.selecting() = false;
    cancelLasso();
    m_navigationController.panning() = false;
    m_brushController.finishStroke();
    m_pointerMovePending = false;
    if (m_pathBuilder.drawing()) {
        m_pathBuilder.finish();
        emit pathBuilderChanged();
    }

    emit contentUpdated();
    update();
    QQuickItem::mouseUngrabEvent();
}

void MapView::hoverMoveEvent(QHoverEvent *event)
{
    if (m_navigationController.panning() || m_selectionController.selecting()) return;
    queuePointerMove(event->position(), true);
    event->accept();
}

void MapView::wheelEvent(QWheelEvent *event)
{
    const int steps = m_wheelSteps.take(*event);
    if (steps == 0) {
        event->setAccepted(event->angleDelta().y() != 0);
        return;
    }

    if (event->modifiers() & Qt::ControlModifier) {
        setFloor(m_navigationController.floor() + steps);
    } else if (event->modifiers() & Qt::AltModifier) {

        static constexpr int kSizes[] = {0, 1, 2, 4, 6, 8, 11};
        int idx = 0;
        for (int i = 0; i < 7; ++i)
            if (kSizes[i] == m_brushController.size()) {
                idx = i;
                break;
            }
        idx = std::clamp(idx + (steps > 0 ? 1 : -1), 0, 6);
        setBrushSize(kSizes[idx]);
    } else {
        zoomAt(steps, event->position().x(), event->position().y());
    }
    event->accept();
}

void MapView::zoomAt(int steps, qreal px, qreal py)
{
    if (steps == 0) return;
    int newSize = static_cast<int>(std::lround(m_navigationController.tileSize() * std::pow(1.2, steps)));
    if (newSize == m_navigationController.tileSize()) newSize += (steps > 0 ? 1 : -1);
    setTileSizeAt(newSize, px, py);
}

void MapView::resetZoomAt(qreal px, qreal py)
{
    setTileSizeAt(32, px, py);
}

void MapView::setTileSizeAt(int newSize, qreal px, qreal py)
{
    newSize = std::clamp(newSize, 1, 256);
    if (newSize == m_navigationController.tileSize()) return;
    const qreal ts = std::max(1, m_navigationController.tileSize());
    const qreal worldX = m_navigationController.originX() + px / ts;
    const qreal worldY = m_navigationController.originY() + py / ts;
    m_navigationController.tileSize() = newSize;
    m_navigationController.originX() = worldX - px / newSize;
    m_navigationController.originY() = worldY - py / newSize;
    emit tileSizeChanged();
    emit contentUpdated();
    update();
}

void MapView::keyPressEvent(QKeyEvent *event)
{
    if (m_generationPaintMode && event->key() == Qt::Key_Escape) {
        m_generationPaintMode = 0;
        m_generationDrawing = false;
        emit generationMaskChanged();
        emit generationBrushStopped();
        event->accept();
        return;
    }

    const auto matches = [this, event](const char *id, const char *defaultShortcut) {
        if (!m_commandHotkeysEnabled) return false;
        const QString binding
            = m_hotkeyBindings.value(QString::fromLatin1(id), QString::fromLatin1(defaultShortcut))
                  .toString();
        if (binding.isEmpty()) return false;
        auto modifiers = event->modifiers()
            & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
        if (event->key() == Qt::Key_Plus) modifiers &= ~Qt::ShiftModifier;
        return QKeySequence::fromString(binding, QKeySequence::PortableText)
            == QKeySequence(QKeyCombination(modifiers, Qt::Key(event->key())));
    };
    if (event->key() == Qt::Key_Escape && m_selectionController.lassoing()) {
        cancelLasso();
        event->accept();
        return;
    }
    if (m_pathBuilder.active()) {
        if (event->key() == Qt::Key_Escape) {
            cancelPathBuilder();
            event->accept();
            return;
        }
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !m_pathBuilder.drawing()) {
            commitPathPreview();
            event->accept();
            return;
        }
    }
    if (matches("floor_up", "+") || matches("floor_up_alternative", "=")) {
        setFloor(m_navigationController.floor() - 1);
        event->accept();
        return;
    }
    if (matches("floor_down", "-")) {
        setFloor(m_navigationController.floor() + 1);
        event->accept();
        return;
    }

    if (matches("show_shade", "Q")) {
        setShowShade(!m_showShade);
        event->accept();
        return;
    }

    if (matches("show_lower_floors", "Ctrl+W")) {
        setShowLowerFloors(!m_showLowerFloors);
        event->accept();
        return;
    }

    if (matches("show_creatures", "F")) {
        setShowCreatures(!m_showCreatures);
        event->accept();
        return;
    }
    if (matches("show_spawns", "S")) {
        setShowSpawns(!m_showSpawns);
        event->accept();
        return;
    }
    if (matches("show_special_zones", "E")) {
        setShowZones(!m_showZones);
        event->accept();
        return;
    }
    if (matches("show_pathing", "O")) {
        setShowPathing(!m_showPathing);
        event->accept();
        return;
    }
    if (matches("show_animation", "L")) {
        setShowAnimations(!m_showAnimations);
        event->accept();
        return;
    }
    if (matches("show_minimap", "M")) {
        setMinimapOn(!m_minimapOn);
        event->accept();
        return;
    }

    if (event->key() == Qt::Key_Space && event->modifiers() == Qt::NoModifier) {
        if (!event->isAutoRepeat()) {
            m_spacePanHeld = true;
            if (!m_navigationController.panning()) setCursor(Qt::OpenHandCursor);
        }
        event->accept();
        return;
    }

    if (event->key() == Qt::Key_Alt && !event->isAutoRepeat()
        && !(event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::MetaModifier))) {
        setEraseMode(false);
        toggleSelectionMode();
        event->accept();
        return;
    }

    if (matches("next_doodad_variant", "R") && !m_brushController.doodadBrush().isEmpty()
        && m_brushController.store()) {
        const int cnt = m_brushController.store()->doodadVariantCount(m_brushController.doodadBrush());
        if (cnt > 1) {
            m_brushController.doodadVariant() = (m_brushController.doodadVariant() + 1) % cnt;
            emit contentUpdated();
            update();
        }
        event->accept();
        return;
    }

    if (matches("rotate", "Z") && !m_selectionController.selected().isEmpty()
        && !m_selectionController.pasting()) {
        rotateSelection();
        event->accept();
        return;
    }

    if (matches("rotate", "Z") && !m_brushController.doodadBrush().isEmpty()) {
        rotateDoodadBrush();
        event->accept();
        return;
    }

    if (matches("delete_selected_top", "Del")) {
        if (!m_selectionController.selected().isEmpty()) deleteSelectedTop();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Escape && m_selectionController.pasting()) {
        cancelPasting();
        event->accept();
        return;
    }

    const int k = event->key();
    if (k == Qt::Key_Left || k == Qt::Key_Right || k == Qt::Key_Up || k == Qt::Key_Down) {
        if (!event->isAutoRepeat() && !m_navigationController.heldArrows().contains(k)) {
            const bool starting = m_navigationController.heldArrows().isEmpty();
            m_navigationController.heldArrows().insert(k);
            if (starting) m_navigationController.arrowClock().restart();
            // Wake the demand-driven renderer. Subsequent movement is advanced
            // by its frame clock, avoiding a second independent 16 ms timer.
            emit contentUpdated();
        }
        event->accept();
        return;
    }
    QQuickItem::keyPressEvent(event);
}

void MapView::keyReleaseEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Space) {
        if (!event->isAutoRepeat()) {
            m_spacePanHeld = false;
            m_navigationController.panning() = false;
            setCursor(m_editController.selectionMode()
                    ? Qt::ArrowCursor
                    : (m_brushController.serverId() > 0 ? Qt::CrossCursor : Qt::ArrowCursor));
        }
        event->accept();
        return;
    }

    const int k = event->key();
    if (!event->isAutoRepeat() && m_navigationController.heldArrows().remove(k)) {
        if (m_navigationController.heldArrows().isEmpty()) {
            const QPointF mouse = m_navigationController.lastMouse();
            if (mouse.x() >= 0 && mouse.y() >= 0 && mouse.x() < width() && mouse.y() < height()) {
                const QPoint hover = tileAtScreen(mouse);
                if (hover.x() != m_hoverX || hover.y() != m_hoverY) {
                    m_hoverX = hover.x();
                    m_hoverY = hover.y();
                    updateHoverText();
                    emit contentUpdated();
                }
            }
        }
        emit contentUpdated();
        event->accept();
        return;
    }
    QQuickItem::keyReleaseEvent(event);
}

void MapView::focusOutEvent(QFocusEvent *event)
{

    m_navigationController.heldArrows().clear();
    m_spacePanHeld = false;
    m_navigationController.panning() = false;
    m_pointerMovePending = false;
    QQuickItem::focusOutEvent(event);
}

bool MapView::advanceNavigationFrame()
{
    if (m_navigationController.heldArrows().isEmpty()) return false;

    const double elapsed = m_navigationController.arrowClock().nsecsElapsed() / 1e9;
    m_navigationController.arrowClock().restart();
    const double dt = std::clamp(elapsed, 0.0, 0.05);
    const int dx = static_cast<int>(m_navigationController.heldArrows().contains(Qt::Key_Right))
        - static_cast<int>(m_navigationController.heldArrows().contains(Qt::Key_Left));
    const int dy = static_cast<int>(m_navigationController.heldArrows().contains(Qt::Key_Down))
        - static_cast<int>(m_navigationController.heldArrows().contains(Qt::Key_Up));
    if (dt <= 0.0 || (dx == 0 && dy == 0)) return false;

    const bool fast = QGuiApplication::keyboardModifiers() & Qt::ShiftModifier;
    const double distance = (fast ? 60.0 : 25.0) * dt;
    m_navigationController.originX() += dx * distance;
    m_navigationController.originY() += dy * distance;

    // The tile below a stationary pointer changes together with the camera.
    const QPointF mouse = m_navigationController.lastMouse();
    if (mouse.x() >= 0 && mouse.y() >= 0 && mouse.x() < width() && mouse.y() < height()) {
        const QPoint hover = tileAtScreen(mouse);
        if (hover.x() != m_hoverX || hover.y() != m_hoverY) {
            m_hoverX = hover.x();
            m_hoverY = hover.y();
            updateHoverText();
        }

        // Arrow-key navigation moves the map below a stationary pointer. Keep
        // an active lasso attached to that pointer as well; otherwise its last
        // point remains in the old map position and the outline jumps on the
        // next mouse event.
        if (m_selectionController.lassoing()) appendLassoPoint(hover);
    }

    emit contentUpdated();
    return true;
}
