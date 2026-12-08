#include "minimapview.h"

#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

MinimapView::MinimapView(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    connect(this, &MinimapView::centerTileChanged, this, [this] { update(); });
    setAcceptedMouseButtons(Qt::LeftButton);

    setRenderTarget(QQuickPaintedItem::FramebufferObject);
}

void MinimapView::setSource(MapView *s)
{
    if (m_source == s) return;
    if (m_source) disconnect(m_source, nullptr, this, nullptr);
    m_source = s;
    m_previewMinimap.invalidate();
    if (m_source) {

        connect(m_source, &MapView::contentUpdated, this, [this] { maybeRepaint(); });
        connect(m_source, &MapView::floorChanged, this, [this] { update(); });
    }
    emit sourceChanged();
    update();
}

void MinimapView::maybeRepaint()
{
    if (!m_source) return;
    if (m_source->editingStrokeActive()) return;
    // Track bitmap and viewport changes that are visible on the minimap.
    // Mouse hover alone changes none of these values, so it needs no repaint.
    const quint32 ver = m_source->minimapVersion();
    const double ox = m_source->renderOriginX(), oy = m_source->renderOriginY();
    const int ts = m_source->tileSize(), fl = m_source->floor();
    const double w = m_source->width(), h = m_source->height();
    if (ver == m_paintedVer && ox == m_lastOx && oy == m_lastOy && ts == m_lastTs && fl == m_lastFloor
        && w == m_lastW && h == m_lastH)
        return;
    m_lastOx = ox;
    m_lastOy = oy;
    m_lastTs = ts;
    m_lastFloor = fl;
    m_lastW = w;
    m_lastH = h;
    update();
}

void MinimapView::setPxPerTile(int v)
{
    v = std::clamp(v, 1, 8);
    if (m_pxPerTile == v) return;
    m_pxPerTile = v;
    emit pxPerTileChanged();
    update();
}

void MinimapView::paint(QPainter *p)
{
    p->fillRect(QRectF(0, 0, width(), height()), QColor(12, 14, 18));
    if (!m_source) return;

    if (m_focusFloor >= 0 && m_previewSourceVersion != m_source->minimapVersion()) {
        m_previewMinimap.invalidate();
        m_previewSourceVersion = m_source->minimapVersion();
    }
    const QImage &img = m_focusFloor >= 0 ? m_source->minimapImageForFloor(m_focusFloor, m_previewMinimap)
                                          : m_source->minimapImage();
    m_paintedVer = m_source->minimapVersion();
    if (img.isNull()) return;

    const double ts = std::max(1, m_source->tileSize());
    const double cx = m_centerTile.x() >= 0 ? m_centerTile.x()
                                            : m_source->renderOriginX() + m_source->width() / (2.0 * ts);
    const double cy = m_centerTile.y() >= 0 ? m_centerTile.y()
                                            : m_source->renderOriginY() + m_source->height() / (2.0 * ts);

    const double tilesW = width() / double(m_pxPerTile);
    const double tilesH = height() / double(m_pxPerTile);

    const double sx
        = (cx - (m_focusFloor >= 0 ? m_previewMinimap.originX() : m_source->minimapOriginX())) - tilesW / 2.0;
    const double sy
        = (cy - (m_focusFloor >= 0 ? m_previewMinimap.originY() : m_source->minimapOriginY())) - tilesH / 2.0;

    // Keep the cached map in the compact Indexed8 format, but rasterize only
    // the small visible region to a format that every Qt Quick OpenGL paint
    // target handles consistently.
    const QSize viewportSize(std::max(1, static_cast<int>(std::ceil(width()))),
        std::max(1, static_cast<int>(std::ceil(height()))));
    QImage viewport(viewportSize, QImage::Format_ARGB32_Premultiplied);
    viewport.fill(QColor(12, 14, 18));
    {
        QPainter viewportPainter(&viewport);
        viewportPainter.setRenderHint(QPainter::SmoothPixmapTransform, false);
        viewportPainter.drawImage(
            QRectF(QPointF(0, 0), QSizeF(viewportSize)), img, QRectF(sx, sy, tilesW, tilesH));
    }
    p->setRenderHint(QPainter::SmoothPixmapTransform, false);
    p->drawImage(QPointF(0, 0), viewport);

    if (m_centerTile.x() >= 0) {
        p->setPen(QPen(Qt::white, 1));
        p->drawLine(QPointF(width() / 2 - 5, height() / 2), QPointF(width() / 2 + 5, height() / 2));
        p->drawLine(QPointF(width() / 2, height() / 2 - 5), QPointF(width() / 2, height() / 2 + 5));
        return;
    }
    const double viewW = m_source->width() / ts * m_pxPerTile;
    const double viewH = m_source->height() / ts * m_pxPerTile;
    p->setPen(QPen(QColor(255, 255, 255, 190), 1));
    p->setBrush(Qt::NoBrush);
    p->drawRect(QRectF(width() / 2.0 - viewW / 2.0, height() / 2.0 - viewH / 2.0, viewW, viewH));
}

void MinimapView::centerMapAt(const QPointF &pos)
{
    if (!m_source) return;
    const double ts = std::max(1, m_source->tileSize());
    const double cx = m_centerTile.x() >= 0 ? m_centerTile.x()
                                            : m_source->renderOriginX() + m_source->width() / (2.0 * ts);
    const double cy = m_centerTile.y() >= 0 ? m_centerTile.y()
                                            : m_source->renderOriginY() + m_source->height() / (2.0 * ts);

    const int tx = static_cast<int>(std::floor(cx + (pos.x() - width() / 2.0) / m_pxPerTile));
    const int ty = static_cast<int>(std::floor(cy + (pos.y() - height() / 2.0) / m_pxPerTile));
    if (m_centerTile.x() >= 0)
        emit tileActivated(tx, ty);
    else
        m_source->centerOnTile(tx, ty, m_source->floor());
}

void MinimapView::mousePressEvent(QMouseEvent *e)
{
    centerMapAt(e->position());
    e->accept();
}

void MinimapView::mouseMoveEvent(QMouseEvent *e)
{

    centerMapAt(e->position());
    e->accept();
}

void MinimapView::wheelEvent(QWheelEvent *e)
{
    const int steps = e->angleDelta().y() / 120;
    if (steps != 0) setPxPerTile(m_pxPerTile + steps);
    e->accept();
}
