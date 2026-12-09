#ifndef OBJECTEDITOR_OTFIREADER_H
#define OBJECTEDITOR_OTFIREADER_H

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

namespace ObjectEditor {

class OtfiReader : public QObject {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool found READ found NOTIFY foundChanged)
    Q_PROPERTY(bool extended READ extended NOTIFY foundChanged)
    Q_PROPERTY(bool transparency READ transparency NOTIFY foundChanged)
    Q_PROPERTY(bool frameDurations READ frameDurations NOTIFY foundChanged)
    Q_PROPERTY(bool frameGroups READ frameGroups NOTIFY foundChanged)
    Q_PROPERTY(QString metadataFile READ metadataFile NOTIFY foundChanged)
    Q_PROPERTY(QString spritesFile READ spritesFile NOTIFY foundChanged)

public:
    explicit OtfiReader(QObject *parent = nullptr);

    Q_INVOKABLE bool loadFromFolder(const QString &folder);

    bool found() const { return m_found; }

    bool extended() const { return m_extended; }

    bool transparency() const { return m_transparency; }

    bool frameDurations() const { return m_frameDurations; }

    bool frameGroups() const { return m_frameGroups; }

    QString metadataFile() const { return m_metadataFile; }

    QString spritesFile() const { return m_spritesFile; }

    QString attributeServer() const { return m_attributeServer; }

    QString metadataController() const { return m_metadataController; }

    int spriteSize() const { return m_spriteSize; }

signals:
    void foundChanged();

private:
    bool m_found = false;
    bool m_extended = false;
    bool m_transparency = false;
    bool m_frameDurations = false;
    bool m_frameGroups = false;
    QString m_metadataFile;
    QString m_spritesFile;
    QString m_attributeServer;
    QString m_metadataController;
    int m_spriteSize = 32;
};

} // namespace ObjectEditor

#endif
