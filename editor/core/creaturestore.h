#ifndef CREATURESTORE_H
#define CREATURESTORE_H

#include <QAbstractListModel>
#include <QString>
#include <QVector>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class CreatureStore : public QAbstractListModel
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int monsterCount READ monsterCount NOTIFY countChanged)
    Q_PROPERTY(int npcCount READ npcCount NOTIFY countChanged)
    Q_PROPERTY(bool hasData READ hasData NOTIFY countChanged)
    Q_PROPERTY(QString errorString READ errorString NOTIFY errorStringChanged)

public:
    struct CreatureType {
        QString name;
        bool isNpc = false;
        int lookType = 0;
        int lookItem = 0; // Server item ID (OT typeex / editor lookitem).
        int lookHead = 0, lookBody = 0, lookLegs = 0, lookFeet = 0;
    };

    enum Roles {
        NameRole = Qt::UserRole + 1,
        IsNpcRole,
        LookTypeRole,
        LookItemRole,
        LookHeadRole,
        LookBodyRole,
        LookLegsRole,
        LookFeetRole,
    };

    explicit CreatureStore(QObject *parent = nullptr);

    Q_INVOKABLE bool loadForVersion(int version);

    Q_INVOKABLE bool loadForDir(const QString &dirName);

    int count() const { return static_cast<int>(m_creatures.size()); }
    int monsterCount() const;
    int npcCount() const;
    bool hasData() const { return !m_creatures.isEmpty(); }
    QString errorString() const { return m_errorString; }

    const CreatureType *byName(const QString &name) const;
    const CreatureType *byNameAndType(const QString &name, bool isNpc) const;
    /** The entry of the wanted kind, or one of the other kind when only that one has this name. */
    const CreatureType *closestMatch(const QString &name, bool isNpc) const;
    const QVector<CreatureType> &creatureTypes() const { return m_creatures; }
    Q_INVOKABLE int rowForCreature(const QString &name, bool isNpc) const;
    Q_INVOKABLE QVariantMap creatureAt(int row) const;
    /** Replaces the original entry, or adds a new one when originalName is empty. */
    Q_INVOKABLE bool saveCreature(const QString &originalName, bool originalIsNpc,
                                  const QString &name, bool isNpc,
                                  int lookType, int lookItem,
                                  int lookHead, int lookBody,
                                  int lookLegs, int lookFeet);
    Q_INVOKABLE bool removeCreature(const QString &name, bool isNpc);
    Q_INVOKABLE QVariantMap importOtFile(const QString &pathOrUrl);
    Q_INVOKABLE QVariantMap importOtFiles(const QVariantList &pathsOrUrls);
    Q_INVOKABLE QVariantMap importOtDirectory(const QString &pathOrUrl);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void countChanged();
    void errorStringChanged();

private:
    friend class ClientLoadService;
    friend struct ClientPreparedState;
    bool loadFile(const QString &path);
    bool saveFile();
    QVariantMap storeImported(QVector<CreatureType> imported,
                              const QStringList &failures);
    void setErrorString(const QString &error);

    QVector<CreatureType> m_creatures;
    QString m_path;
    /** Set when the profile file exists but could not be read; saving then would replace it with partial data. */
    QString m_unreadableFileError;
    QString m_errorString;
};

#endif
