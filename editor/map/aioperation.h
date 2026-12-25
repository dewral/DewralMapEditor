#ifndef AIOPERATION_H
#define AIOPERATION_H

#include <QJsonArray>
#include <QPoint>
#include <QString>
#include <QStringList>
#include <QVector>

/** One change the AI asks for, with the tiles it concerns. */
struct AiOperation {
    QString type;
    int z = 0;
    QVector<QPoint> cells;
    QString brush;
    /** Which variant of a doodad brush to place, or -1 for a random one. */
    int variant = -1;
    /** Share of the tiles in percent that get the change, picked at random. */
    int chance = 100;
    /** Gather what is placed by chance in groves instead of spreading it evenly. */
    bool groves = false;
    /** Ground brushes the change is limited to; empty for any tile. */
    QStringList on;
    /** Ground brushes that have to lie one floor below, so that hills rest on hills; empty for any tile. */
    QStringList above;
    /** Least distance in tiles from the edge of the ground named in on and above, as for ledges. */
    int inset = 0;
    QString door;
    bool open = false;
    QVector<quint16> itemIds;
    /** For add_ramp: where the ramp leads up to, empty for any direction, and how many tiles wide it is. */
    QString direction;
    int lanes = 1;
    /** Weight of each entry in itemIds. */
    QVector<int> chances;
    int count = 0;
    /** Taken from a list of single items, where a ground such as a hole replaces the ground of its tile. */
    bool listed = false;
    bool borders = true;
    /** Keep the tiles walkable: nothing is scattered on them and boulders of borders are taken away. */
    bool keepClear = false;

    /** Most operations and tiles that one call may contain. */
    static constexpr int kMaxOperations = 5000;
    static constexpr int kMaxCells = 1000000;

    /**
     * Reads the operations of a call in order. A "plan" becomes one operation per character and legend
     * entry. Natural shapes follow from the seed. All coordinates are counted from origin. Returns an
     * error the AI can act on, or an empty string.
     */
    static QString readAll(
        const QJsonArray &source, QVector<AiOperation> &operations, quint32 seed, const QPoint &origin);
};

#endif
