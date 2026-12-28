#ifndef AIMAPTOOLS_H
#define AIMAPTOOLS_H

#include <QImage>
#include <QJsonObject>
#include <QRect>
#include <QString>

#include "mapview.h"

class BrushStore;
class TilesetStore;

/**
 * Read tools of the AI connection. Each returns an MCP tool result.
 *
 * Results are compact text instead of JSON, because an area of the map is mostly numbers and the AI
 * pays for every character it reads.
 */
namespace AiMapTools {

/** Reads x, y, z, width and height. Returns an error the AI can act on, or an empty string. */
QString areaFromArguments(
    const QJsonObject &arguments, int maximumSide, int maximumTiles, QRect &area, int &z);

/** Reads the map, or as it would be with the draft or waiting proposal of the AI. */
QJsonObject readArea(const MapView &view, const QRect &area, int z, bool withProposal);
/** Leaves out brushes and items that the loaded client does not have. */
QJsonObject listBrushes(
    const MapView &view, const BrushStore &brushes, const QString &kind, const QString &search);
QJsonObject findItems(const MapView &view, const QJsonObject &arguments);

/**
 * Draws items next to their server IDs, so that the AI can choose by look when names are missing. Takes
 * item_ids, a doodad brush, or a palette with an optional page; without any of them it lists the palettes.
 */
QJsonObject viewItems(const MapView &view, const BrushStore &brushes, const TilesetStore *palettes,
    const QJsonObject &arguments);
QJsonObject accessResult(const MapView::AiAccess &access, const QRect &area);

/** Scales a map picture down to a size AI apps accept and adds map coordinates on the edges. */
QJsonObject pictureResult(const QImage &picture, const QRect &area, int z, const QString &caption);
}

#endif
