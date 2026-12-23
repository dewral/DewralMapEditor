#ifndef TILESETSTORE_H
#define TILESETSTORE_H

#include <QObject>
#include <QStringList>
#include <QHash>
#include <QSet>
class OtbReader;
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class TilesetStore : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int revision READ revision NOTIFY tilesetsChanged)
    Q_PROPERTY(QString errorString READ errorString NOTIFY errorStringChanged)

public:
    explicit TilesetStore(QObject *parent = nullptr);

    void setItemSource(OtbReader *source);
    int revision() const { return m_revision; }
    QString errorString() const { return m_errorString; }

    Q_INVOKABLE bool loadForVersion(int clientVersion);

    Q_INVOKABLE bool loadForDir(const QString &dirName);
    Q_INVOKABLE void clear();

    Q_INVOKABLE QStringList namesFor(const QString &category) const;

    Q_INVOKABLE QVariantList entriesFor(const QString &category, const QString &name) const;
    Q_INVOKABLE QVariantList itemsFor(const QString &category, const QString &name) const;
    Q_INVOKABLE QString tilesetForItem(const QString &category, int serverId) const;

    Q_INVOKABLE bool isCustomOnly(const QString &category, const QString &name) const;

    Q_INVOKABLE bool newTileset(const QString &category, const QString &name,
                               const QVariantList &serverIds = QVariantList());

    Q_INVOKABLE bool renameTileset(const QString &category, const QString &name,
                                   const QString &newName);

    Q_INVOKABLE bool deleteTileset(const QString &category, const QString &name);

    Q_INVOKABLE bool addItem(const QString &category, const QString &name, int serverId);
    Q_INVOKABLE bool addItems(const QString &category, const QString &name,
                              const QVariantList &serverIds);

    Q_INVOKABLE bool removeItem(const QString &category, const QString &name, int serverId);
    Q_INVOKABLE QStringList monstersFor(const QString &name) const;
    Q_INVOKABLE bool newMonsterCollection(const QString &name, const QString &monster);
    Q_INVOKABLE bool addMonsterToCollection(const QString &name, const QString &monster);
    Q_INVOKABLE bool removeMonsterFromCollection(const QString &name, const QString &monster);

signals:
    void tilesetsChanged();
    void errorStringChanged();

private:
    friend class ClientLoadService;
    friend struct ClientPreparedState;
    bool loadJson();
    bool saveJson();
    bool createTileset(const QString &category, const QString &name,
                       const QVariantList &serverIds, const QString &monster);
    bool saveMonsters(const QString &name, const QStringList &monsters);
    void setErrorString(const QString &message);
    void bump();
    void rebuildRawOthers();
    OtbReader *m_itemSource = nullptr;
    QVariantList m_rawOthers;
    QSet<int> m_rawOtherIds;

    bool m_preparedPublication = false;
    int m_revision = 0;
    QString m_path;
    /** Set when the profile file exists but could not be read; saving then would replace it with partial data. */
    QString m_unreadableFileError;
    QString m_errorString;

    QHash<QString, QStringList> m_names;
    QHash<QString, QHash<QString, QVariantList>> m_items;
    QHash<QString, QStringList> m_collectionMonsters;
};

#endif
