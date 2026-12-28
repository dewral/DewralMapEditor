#ifndef BRUSHSTORE_H
#define BRUSHSTORE_H

#include <QObject>
#include <QHash>
#include <QJsonObject>
#include <QMap>
#include <QVariantList>
#include <QVariantMap>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QtQml/qqmlregistration.h>
#include <array>

class QRandomGenerator;

class BrushStore : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int revision READ revision NOTIFY brushesChanged)
public:
    explicit BrushStore(QObject *parent = nullptr);

    Q_INVOKABLE QStringList groundBrushNames() const;
    int groundBrushLookId(const QString &name) const;
    Q_INVOKABLE QStringList wallBrushNames() const;
    Q_INVOKABLE QStringList doodadBrushNames() const;
    QStringList carpetBrushNames() const;
    QStringList tableBrushNames() const;
    QJsonObject generationCatalog() const;
    int revision() const { return m_revision; }

    Q_INVOKABLE QStringList prefabPaletteNames() const;
    Q_INVOKABLE QVariantList prefabsForPalette(const QString &palette) const;
    Q_INVOKABLE QVariantMap prefabEdit(const QString &name) const;
    /** Adds a prefab, or replaces the one called originalName; the name of any other doodad is refused. */
    Q_INVOKABLE bool savePrefab(const QString &name, const QString &palette, const QVariantList &tiles,
        const QString &originalName = QString());
    Q_INVOKABLE QVariantMap saveRandomDoodad(const QString &name, const QString &palette,
                                            const QVariantList &items,
                                            const QString &originalName);
    Q_INVOKABLE bool deletePrefab(const QString &name);
    Q_INVOKABLE bool renamePrefabPalette(const QString &oldName,
                                         const QString &newName);
    Q_INVOKABLE bool deletePrefabsForPalette(const QString &palette);
    Q_INVOKABLE bool isPrefab(const QString &name) const { return m_prefabs.contains(name); }
    Q_INVOKABLE int prefabLookId(const QString &name) const;

    Q_INVOKABLE QVariantMap groundBrushEdit(const QString &name) const;

    Q_INVOKABLE bool saveGroundBrush(const QString &name, int zorder,
                                     const QVariantList &items,
                                     const QVariantList &borderBlocks,
                                     const QVariantList &optionalTiles,
                                     const QString &originalName = QString());
    Q_INVOKABLE bool deleteGroundBrush(const QString &name);

    Q_INVOKABLE QVariantList wallBrushEdit(const QString &name) const;
    Q_INVOKABLE bool deleteWallBrush(const QString &name);
    Q_INVOKABLE QStringList advancedBrushNames(const QString &kind) const;
    Q_INVOKABLE QVariantMap advancedBrushEdit(const QString &kind, const QString &name) const;
    Q_INVOKABLE QVariantMap saveAdvancedBrush(const QString &kind, const QString &name,
                                             const QString &originalName, const QVariantMap &draft);
    Q_INVOKABLE QVariantMap learnBrushSelection(const QString &kind, const QVariantList &tiles) const;

signals:

    void brushesChanged();
    void saveFailed(const QString &error);
    void advancedBrushRenamed(const QString &kind, const QString &oldName,
                              const QString &newName);

public:

    Q_INVOKABLE bool loadForVersion(int clientVersion);

    Q_INVOKABLE bool loadForDir(const QString &dirName);

    /** Reason why the last save could not be written; empty when the brush itself was rejected. */
    Q_INVOKABLE QString errorString() const { return m_errorString; }
    Q_INVOKABLE void clear();
    Q_INVOKABLE bool hasData() const { return !m_grounds.isEmpty(); }

    QString groundBrushForServerId(int serverId) const { return m_groundByServerId.value(serverId); }
    QString groundBrushForItem(int serverId) const;
    QHash<int, QString> groundBrushAssignments() const { return m_groundByServerId; }
    Q_INVOKABLE QStringList searchAliasesForServerId(int serverId) const;
    Q_INVOKABLE bool isGroundBrushItem(int serverId) const { return m_groundByServerId.contains(serverId); }
    Q_INVOKABLE bool isGroundBrush(const QString &name) const { return m_grounds.contains(name); }
    bool groundBrushHasOptional(const QString &name) const;
    /** Whether two different ground brushes meet without a border, as floors inside buildings do. */
    bool areFriends(const QString &first, const QString &second) const;

    int pickGroundItem(const QString &name) const;
    /** Item IDs of a ground brush, each with its own chance. */
    QVector<QPair<int, int>> groundBrushItems(const QString &name) const;

    bool isManagedBorderItem(int serverId) const { return m_borderItemIds.contains(serverId); }
    int rotatedSelectionBorderItem(int serverId, int quarterTurns) const;
    int rotatedSelectionWallItem(int serverId, int quarterTurns) const;
    bool isOptionalBorderItem(int serverId) const { return m_optionalBorderItemIds.contains(serverId); }

    QVector<int> computeBorderItems(const QString &center, const QStringList &neighbours8,
                                    bool tileHasOptional) const;

    Q_INVOKABLE bool hasWallData() const { return !m_walls.isEmpty(); }

    QString wallBrushForServerId(int serverId) const { return m_wallByServerId.value(serverId); }
    Q_INVOKABLE bool isWallBrushItem(int serverId) const { return m_wallByServerId.contains(serverId); }
    Q_INVOKABLE bool isWallBrush(const QString &name) const { return m_walls.contains(name); }
    Q_INVOKABLE bool isDoorItem(int serverId) const { return m_doors.contains(serverId); }
    Q_INVOKABLE bool canSwitchDoor(int serverId) const;
    Q_INVOKABLE bool isDoorOpen(int serverId) const;
    Q_INVOKABLE int switchedDoorItem(int serverId) const;
    int doorBrushItem(int wallServerId, int exampleDoorId) const;
    /**
     * The door of a type such as "normal" or "window" that fits a wall piece, or 0 when the wall has none.
     * Many walls have windows in one state only, so a window may come in the other state.
     */
    int doorItemForWall(int wallServerId, const QString &type, bool open) const;
    QStringList doorTypesForWall(int wallServerId) const;
    /** Whether a creature can get past this door or archway, if need be after opening it. */
    bool isPassableDoor(int serverId) const;

    int wallPoleItem(const QString &name) const;

    /** Picks a wall piece for the walls next to it. Returns current when that piece already fits. */
    int computeWallItem(const QString &name, bool n, bool w, bool e, bool s, int current = 0) const;

    Q_INVOKABLE bool hasDoodadData() const { return !m_doodads.isEmpty(); }
    QString doodadBrushForServerId(int serverId) const { return m_doodadByServerId.value(serverId); }
    QString doodadBrushForItem(int serverId) const;
    QHash<int, QString> doodadBrushAssignments() const { return m_doodadByServerId; }
    Q_INVOKABLE bool isDoodadBrushItem(int serverId) const { return m_doodadByServerId.contains(serverId); }
    Q_INVOKABLE bool isDoodadBrush(const QString &name) const { return m_doodads.contains(name); }

    struct DoodadTile { int dx = 0, dy = 0, dz = 0; QVector<int> items; };

    QVector<DoodadTile> pickDoodad(const QString &name) const;
    QVector<DoodadTile> pickDoodad(const QString &name, QRandomGenerator &random) const;

    int doodadVariantCount(const QString &name) const;

    QVector<DoodadTile> doodadVariantTiles(const QString &name, int index) const;

    QVector<DoodadTile> doodadPreviewTiles(const QString &name) const;

    QVector<int> doodadItemIds(const QString &name) const;

    bool isCarpetBrush(const QString &name) const { return m_carpets.contains(name); }
    QString carpetBrushForServerId(int serverId) const { return m_carpetByServerId.value(serverId); }
    Q_INVOKABLE bool isCarpetBrushItem(int serverId) const { return m_carpetByServerId.contains(serverId); }

    /**
     * Picks the carpet piece for a tile from the neighbours that hold the same carpet. As in RME, an alignment
     * names the side where the carpet continues, not the finished edge: "s" is the north edge and "cse" the
     * north-west corner. Returns current when that piece already fits.
     */
    int computeCarpetItem(const QString &name, bool nw, bool n, bool ne, bool w, bool e, bool sw, bool s,
        bool se, int current = 0) const;

    /** Item IDs of a carpet or table brush by alignment, such as "n", "cnw", "center" or "horizontal". */
    QMap<QString, QVector<int>> carpetBrushPieces(const QString &name) const;
    QMap<QString, QVector<int>> tableBrushPieces(const QString &name) const;

    bool isTableBrush(const QString &name) const { return m_tables.contains(name); }
    QString tableBrushForServerId(int serverId) const { return m_tableByServerId.value(serverId); }
    Q_INVOKABLE bool isTableBrushItem(int serverId) const { return m_tableByServerId.contains(serverId); }
    /** Picks a table piece for the pieces next to it. Returns current when that piece already fits. */
    int computeTableItem(const QString &name, bool n, bool w, bool e, bool s, int current = 0) const;

private:
    friend class ClientLoadService;
    friend struct ClientPreparedState;
    struct WeightedNode {
        QVector<QPair<int, int>> items;
        int totalChance = 0;
    };
    struct BorderDef {
        std::array<WeightedNode, 13> align;
    };
    struct BorderBlock {
        bool outer = true;
        QString to;
        QString borderKey;
    };
    struct GroundDef {
        int zorder = 0;
        int lookid = 0;
        QVector<QPair<int, int>> items;
        int totalChance = 0;
        QVector<BorderBlock> borders;
        QSet<QString> friends;
        bool friendsAll = false;
        bool hateFriends = false;
        QString optional;

        bool hasOuter = false, hasInner = false, hasZilchOuter = false, hasZilchInner = false;

        bool hasOptional() const { return !optional.isEmpty(); }
        bool outerBorderFlag() const { return hasOuter || hasOptional(); }
        bool innerBorderFlag() const { return hasInner; }
        bool outerZilchFlag() const { return hasZilchOuter || hasOptional(); }
        bool innerZilchFlag() const { return hasZilchInner; }
        bool useSoloOptional = false;
    };

    QString getBrushTo(const QString &firstName, const QString &secondName) const;

    bool friendOf(const GroundDef &self, const QString &otherName) const;
    const BorderDef *borderTiles(const QString &key) const;
    int pickWeightedItem(const WeightedNode &node) const;

    const GroundDef *groundDef(const QString &name) const;

    struct WallDef {
        int lookid = 0;
        struct Node {
            QVector<QPair<int, int>> items;
            int total = 0;
        };
        std::array<Node, 17> align;
    };
    int pickWallFromNode(const WallDef::Node &node) const;
    const WallDef *wallDef(const QString &name) const;

    struct DoodadDef {
        int lookid = 0;
        struct Composite { int chance = 0; QVector<DoodadTile> tiles; };
        struct Alt {
            QVector<QPair<int, int>> singles;
            int singleTotal = 0;
            QVector<Composite> composites;
            int compositeTotal = 0;
        };
        QVector<Alt> alts;
    };
    const DoodadDef *doodadDef(const QString &name) const;

    QHash<QString, BorderDef> m_borders;
    QHash<QString, GroundDef> m_grounds;
    QHash<int, QString> m_groundByServerId;
    QSet<int> m_borderItemIds;
    QSet<int> m_optionalBorderItemIds;
    QHash<int, QStringList> m_borderBrushAliases;

    QHash<QString, WallDef> m_walls;
    QHash<int, QString> m_wallByServerId;
    QHash<int, int> m_wallAlignByServerId;
    struct DoorDef {
        int switchTo = 0;
        bool open = false;
        bool locked = false;
        QString brush;
        QString type;
        int align = 0;
    };
    QHash<int, DoorDef> m_doors;

    QHash<QString, DoodadDef> m_doodads;
    QHash<int, QString> m_doodadByServerId;
    QHash<int, QString> m_doodadMembersByServerId;
    QSet<QString> m_prefabs;
    QHash<QString, QString> m_prefabPalettes;

    struct ConnectedDef {
        struct Node {
            QVector<QPair<int, int>> items;
            int total = 0;
        };
        QHash<QString, Node> align;
    };
    QHash<QString, ConnectedDef> m_carpets;
    QHash<int, QString> m_carpetByServerId;
    QHash<QString, ConnectedDef> m_tables;
    QHash<int, QString> m_tableByServerId;
    static QMap<QString, QVector<int>> connectedPieces(const ConnectedDef &def);
    int pickConnectedItem(const ConnectedDef &def, const QString &alignment, const QString &fallback,
        int current = 0) const;

    void parseRoot(const QJsonObject &root);
    bool saveJson();
    /** Saves the new contents of brushes.json and publishes them; on failure the old contents stay in use. */
    bool commitRoot(const QJsonObject &root);
    bool commitCollection(const QString &kind, const QJsonObject &collection);
    QJsonObject m_rawRoot;
    QString m_path;
    /** Set when the profile file exists but could not be read; saving then would replace it with partial data. */
    QString m_unreadableFileError;
    QString m_errorString;
    int m_revision = 0;
};

#endif
