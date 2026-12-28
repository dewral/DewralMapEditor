#ifndef MAPSELECTIONCONTROLLER_H
#define MAPSELECTIONCONTROLLER_H

#include "otbmreader.h"

#include <QHash>
#include <QPointer>
#include <QSet>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QVector>
#include <QtGlobal>
#include <vector>

struct MapClipboardTile {
    int dx = 0;
    int dy = 0;
    int dz = 0;
    std::vector<OtbmMapItem> items;
    QString creature;
    int spawntime = 60;
    bool npc = false;
    uint8_t direction = 0;
    int spawnRadius = 0;
    int npcRadius = 0;
    QVector<OtbmSpawnAlternative> monsterChoices;
    TileZoneIds zoneIds;
    uint32_t houseId = 0;
    uint32_t flags = 0;
};

class MapSelectionController
{
public:
    // Nonnegative values are item indices; -2 is a creature, -3 a spawn.
    QHash<quint64, int> entities;
    bool pixelPerfect = false;
    /** Map the clipboard was copied from; its house IDs mean nothing in another map. */
    QPointer<OtbmReader> clipboardMap;
    // Tiles of the last box selection, including positions where the map has no tile yet.
    QRect selectedBox;
    int selectedBoxFloor = 0;
    int entity(quint64 key) const { return entities.value(key, -1); }
    QSet<quint64> &selected() { return m_selected; }
    const QSet<quint64> &selected() const { return m_selected; }
    QSet<quint64> &selectedChunks() { return m_selectedChunks; }
    const QSet<quint64> &selectedChunks() const { return m_selectedChunks; }
    QSet<quint64> &rubberBase() { return m_rubberBase; }
    const QSet<quint64> &rubberBase() const { return m_rubberBase; }
    std::vector<MapClipboardTile> &clipboard() { return m_clipboard; }
    const std::vector<MapClipboardTile> &clipboard() const { return m_clipboard; }

    int &floorMode() { return m_floorMode; }
    int floorMode() const { return m_floorMode; }
    bool &compensated() { return m_compensated; }
    bool compensated() const { return m_compensated; }
    bool &wholeStack() { return m_wholeStack; }
    bool wholeStack() const { return m_wholeStack; }
    bool &selecting() { return m_selecting; }
    bool selecting() const { return m_selecting; }
    bool &lassoMode() { return m_lassoMode; }
    bool lassoMode() const { return m_lassoMode; }
    bool &lassoing() { return m_lassoing; }
    bool lassoing() const { return m_lassoing; }
    QVector<QPoint> &lassoPoints() { return m_lassoPoints; }
    const QVector<QPoint> &lassoPoints() const { return m_lassoPoints; }
    QSet<quint64> &lassoBase() { return m_lassoBase; }
    const QSet<quint64> &lassoBase() const { return m_lassoBase; }
    int &lassoOperation() { return m_lassoOperation; }
    int lassoOperation() const { return m_lassoOperation; }
    bool &pasting() { return m_pasting; }
    bool pasting() const { return m_pasting; }
    int &anchorX() { return m_anchorX; }
    int anchorX() const { return m_anchorX; }
    int &anchorY() { return m_anchorY; }
    int anchorY() const { return m_anchorY; }
    int &rubberX() { return m_rubberX; }
    int rubberX() const { return m_rubberX; }
    int &rubberY() { return m_rubberY; }
    int rubberY() const { return m_rubberY; }
    bool &moving() { return m_moving; }
    bool moving() const { return m_moving; }
    bool &moveChanged() { return m_moveChanged; }
    bool moveChanged() const { return m_moveChanged; }
    int &moveSourceX() { return m_moveSourceX; }
    int moveSourceX() const { return m_moveSourceX; }
    int &moveSourceY() { return m_moveSourceY; }
    int moveSourceY() const { return m_moveSourceY; }
    int &moveSourceZ() { return m_moveSourceZ; }
    int moveSourceZ() const { return m_moveSourceZ; }
    int &moveServerId() { return m_moveServerId; }
    int moveServerId() const { return m_moveServerId; }

private:
    QSet<quint64> m_selected;
    QSet<quint64> m_selectedChunks;
    QSet<quint64> m_rubberBase;
    std::vector<MapClipboardTile> m_clipboard;
    int m_floorMode = 0;
    bool m_compensated = true;
    bool m_wholeStack = false;
    bool m_selecting = false;
    bool m_lassoMode = false;
    bool m_lassoing = false;
    QVector<QPoint> m_lassoPoints;
    QSet<quint64> m_lassoBase;
    int m_lassoOperation = 0;
    bool m_pasting = false;
    int m_anchorX = 0;
    int m_anchorY = 0;
    int m_rubberX = 0;
    int m_rubberY = 0;
    bool m_moving = false;
    bool m_moveChanged = false;
    int m_moveSourceX = 0;
    int m_moveSourceY = 0;
    int m_moveSourceZ = 0;
    int m_moveServerId = 0;
};

#endif
