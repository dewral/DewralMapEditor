#ifndef AISHAPE_H
#define AISHAPE_H

#include <QPoint>
#include <QRect>
#include <QVector>

/**
 * Natural shapes for terrain made by the AI, which would otherwise have to draw every tile of a coast or a
 * path itself. The same seed gives the same shape.
 */
namespace AiShape {

/** An irregular patch that touches all sides of the area, for lakes, groves, caves and hills. */
QVector<QPoint> blob(const QRect &area, int roughness, quint32 seed);

/** A winding strip of changing width through the points, for paths, rivers and tunnels. */
QVector<QPoint> path(const QVector<QPoint> &points, int width, int roughness, quint32 seed);

/**
 * Chance in percent for each cell so that placed objects gather in groves with clearings between them.
 * The average stays near the given chance.
 */
QVector<int> groveChances(const QVector<QPoint> &cells, int chance, quint32 seed);

}

#endif
