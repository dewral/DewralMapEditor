#ifndef OTBREADER_H
#define OTBREADER_H

#include <QAbstractListModel>
#include <QHash>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <cstdint>
#include <vector>
#include "otbmitemtypes.h"

class DatReader;
class ItemsXmlReader;
struct AppearanceItemInfo;

enum class OtbItemGroup : uint8_t {
    None = 0,
    Ground = 1,
    Container = 2,
    Weapon = 3,
    Ammunition = 4,
    Armor = 5,
    Changes = 6,
    Teleport = 7,
    MagicField = 8,
    Writeable = 9,
    Key = 10,
    Splash = 11,
    Fluid = 12,
    Door = 13,
    Deprecated = 14,
    Podium = 15
};

struct OtbItem {
    uint16_t server_id = 0;
    uint16_t client_id = 0;
    uint8_t group = 0;
    uint32_t flags = 0;
    QString name;
    QString description;
    uint16_t speed = 0;
    uint16_t max_text_length = 0;
    uint8_t light_level = 0;
    uint8_t light_color = 0;
    int8_t stack_order = 0;

    bool is_unpassable = false;
    bool blocks_missiles = false;
    bool blocks_pathfinder = false;
    bool has_elevation = false;
    bool is_useable = false;
    bool is_pickupable = false;
    bool is_moveable = true;
    bool is_stackable = false;
    bool always_on_top = false;
    bool is_readable = false;
    bool is_rotatable = false;
    bool is_hangable = false;
    bool hook_east = false;
    bool hook_south = false;
};

class OtbReader : public QAbstractListModel
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int itemCount READ itemCount NOTIFY itemCountChanged)
    Q_PROPERTY(bool loaded READ isLoaded NOTIFY loadedChanged)
    Q_PROPERTY(QString errorString READ errorString NOTIFY errorChanged)
    Q_PROPERTY(quint32 majorVersion READ majorVersion NOTIFY loadedChanged)
    Q_PROPERTY(quint32 minorVersion READ minorVersion NOTIFY loadedChanged)
    Q_PROPERTY(quint32 buildNumber READ buildNumber NOTIFY loadedChanged)

public:
    enum ItemRoles {
        ItemIdRole = Qt::UserRole + 1,
        ServerIdRole,
        ClientIdRole,
        NameRole,
        GroupRole,
        SpriteIdsRole,
        ItemWidthRole,
        ItemHeightRole,
        LayersRole,
        IsRenderableRole,
        IsGroundRole,
        IsStackableRole,
        IsContainerRole,
        IsUnpassableRole
    };

    explicit OtbReader(QObject *parent = nullptr);
    ~OtbReader() override;

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int itemCount() const { return static_cast<int>(m_items.size()); }
    bool isLoaded() const { return m_loaded; }
    QString errorString() const { return m_errorString; }
    quint32 majorVersion() const { return m_majorVersion; }
    quint32 minorVersion() const { return m_minorVersion; }
    quint32 buildNumber() const { return m_buildNumber; }
    OtbmItemTypes otbmItemTypes() const;

    void setDatReader(DatReader *datReader);

    void setItemsXml(ItemsXmlReader *itemsXml);

    Q_INVOKABLE bool loadFile(const QString &path);
    // Tibia 13+/15.x (Canary): there is no items.otb. OTBM stores client ids,
    // so every appearance object becomes an item whose server id equals its
    // client id; flags, group and top order come from the appearance flags
    // and from items.xml ("type" attribute) when one is loaded.
    bool buildFromAppearances(const DatReader &dat,
                              const QHash<uint16_t, AppearanceItemInfo> &info);
    bool isAppearanceItemSet() const { return m_appearanceItems; }
    Q_INVOKABLE int clientIdForServerId(int serverId) const;
    Q_INVOKABLE QString nameForServerId(int serverId) const;

    Q_INVOKABLE int rowForServerId(int serverId) const;

    int topOrderForServerId(int serverId) const;
    uint32_t rawFlagsForServerId(int serverId) const;
    uint32_t floorChangeFlagsForServerId(int serverId) const;

    Q_INVOKABLE int groupForServerId(int serverId) const;

    Q_INVOKABLE QString groupNameForServerId(int serverId) const;

    Q_INVOKABLE bool isTeleportItem(int serverId) const;
    bool blocksPathForServerId(int serverId) const;
    bool isUnpassableForServerId(int serverId) const;
    bool isClientUnpassableForServerId(int serverId) const;
    bool isClientGroundForServerId(int serverId) const;
    Q_INVOKABLE int rotateToForServerId(int serverId) const;
    // Like RME: the OTB rune group or client-charges flag, or a "charges"
    // attribute in items.xml, makes an item chargeable.
    bool isChargeableForServerId(int serverId) const;
    int defaultChargesForServerId(int serverId) const;
    Q_INVOKABLE QVariantMap detailsAt(int row) const;
    Q_INVOKABLE QVariantMap findItems(const QVariantMap &query) const;
    Q_INVOKABLE QVariantList assetItemRows(const QString &query) const;
    Q_INVOKABLE QString assetItemName(int clientId) const;

signals:
    void itemCountChanged();
    void loadedChanged();
    void errorChanged();

private:
    friend class ClientLoadService;
    friend struct ClientPreparedState;
    static uint8_t mapGroup(uint8_t group);

    void reset();
    void setError(const QString &message);
    void refreshDatRoles();

    std::vector<OtbItem> m_items;
    QHash<uint16_t, int> m_serverIdToRow;
    QHash<uint16_t, int> m_clientIdToRow;
    DatReader *m_datReader = nullptr;
    ItemsXmlReader *m_itemsXml = nullptr;

    uint32_t m_majorVersion = 0;
    uint32_t m_minorVersion = 0;
    uint32_t m_buildNumber = 0;
    bool m_appearanceItems = false;
    bool m_loaded = false;
    QString m_errorString;
};

#endif
