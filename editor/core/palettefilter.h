#ifndef PALETTEFILTER_H
#define PALETTEFILTER_H

#include <QAbstractListModel>
#include <QPointer>
#include <QSet>
#include <QHash>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class BrushStore;
class SprReader;
Q_MOC_INCLUDE("brushstore.h")
Q_MOC_INCLUDE("sprreader.h")

class PaletteFilter : public QAbstractListModel
{
    Q_OBJECT
    QML_NAMED_ELEMENT(PaletteFilter)
    Q_PROPERTY(QAbstractItemModel *sourceModel READ sourceModel WRITE setSourceModel NOTIFY sourceModelChanged)
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)
    Q_PROPERTY(QString searchText READ searchText WRITE setSearchText NOTIFY searchTextChanged)
    Q_PROPERTY(BrushStore *brushStore READ brushStore WRITE setBrushStore NOTIFY brushStoreChanged)
    Q_PROPERTY(SprReader *sprReader READ sprReader WRITE setSprReader NOTIFY sprReaderChanged)
    Q_PROPERTY(bool hideInvisibleSprites READ hideInvisibleSprites WRITE setHideInvisibleSprites NOTIFY hideInvisibleSpritesChanged)
    Q_PROPERTY(bool useDoodadPreviews READ useDoodadPreviews WRITE setUseDoodadPreviews NOTIFY useDoodadPreviewsChanged)
    Q_PROPERTY(bool hideNamedItems READ hideNamedItems WRITE setHideNamedItems NOTIFY hideNamedItemsChanged)

public:
    explicit PaletteFilter(QObject *parent = nullptr);

    QAbstractItemModel *sourceModel() const { return m_sourceModel; }
    void setSourceModel(QAbstractItemModel *model);
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString mode() const { return m_mode; }
    void setMode(const QString &m);
    QString searchText() const { return m_search; }
    void setSearchText(const QString &t);
    BrushStore *brushStore() const { return m_brushStore; }
    void setBrushStore(BrushStore *store);
    SprReader *sprReader() const { return m_sprReader; }
    void setSprReader(SprReader *reader);
    bool hideInvisibleSprites() const { return m_hideInvisibleSprites; }
    void setHideInvisibleSprites(bool hide);
    bool useDoodadPreviews() const { return m_useDoodadPreviews; }
    void setUseDoodadPreviews(bool use);
    bool hideNamedItems() const { return m_hideNamedItems; }
    void setHideNamedItems(bool hide);
    Q_INVOKABLE bool itemHasVisibleSprite(int serverId) const;
    Q_INVOKABLE bool doodadHasVisibleSprite(const QString &name) const;

    Q_INVOKABLE void setIds(const QVariantList &ids);
    Q_INVOKABLE void setOrderedIds(const QVariantList &ids);

    Q_INVOKABLE int rowForServerId(int serverId, const QString &brush = {}) const;
    Q_INVOKABLE int serverIdAtRow(int row) const;

signals:
    void sourceModelChanged();
    void modeChanged();
    void searchTextChanged();
    void brushStoreChanged();
    void sprReaderChanged();
    void hideInvisibleSpritesChanged();
    void useDoodadPreviewsChanged();
    void hideNamedItemsChanged();

private:
    enum EntryRole { BrushNameRole = Qt::UserRole + 1000, BrushKindRole };
    struct Row {
        int sourceRow;
        QString brush;
        QString kind;
    };

    bool acceptsRow(const QModelIndex &index, const QString &brush, const QString &kind) const;
    void rebuild();

    QPointer<QAbstractItemModel> m_sourceModel;
    QList<Row> m_rows;
    QHash<int, int> m_firstRowsById;
    QHash<QString, int> m_rowsByBrush;
    QVariantList m_orderedEntries;
    bool m_ordered = false;
    QString m_mode = QStringLiteral("all");
    QString m_search;
    int m_searchRangeFrom = -1;
    int m_searchRangeTo = -1;
    QSet<int> m_ids;
    BrushStore *m_brushStore = nullptr;
    SprReader *m_sprReader = nullptr;
    bool m_hideInvisibleSprites = false;
    bool m_useDoodadPreviews = true;
    bool m_hideNamedItems = false;
};

#endif
