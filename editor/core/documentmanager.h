#ifndef DOCUMENTMANAGER_H
#define DOCUMENTMANAGER_H

#include "otbmreader.h"

#include <QObject>
#include <QVariantList>
#include <QVector>
#include <QHash>
#include <QTimer>
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QPointer>
#include <QLockFile>
#include <memory>
#include <vector>
#include <QtQml/qqmlregistration.h>

class DocumentManager : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int count READ count NOTIFY tabsChanged)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentChanged)
    Q_PROPERTY(OtbmReader *current READ current NOTIFY currentChanged)

    Q_PROPERTY(QVariantList tabs READ tabs NOTIFY tabsChanged)
    Q_PROPERTY(QVariantList recoveries READ recoveries NOTIFY recoveriesChanged)
    Q_PROPERTY(int recoveryCount READ recoveryCount NOTIFY recoveriesChanged)
    Q_PROPERTY(bool hasDirtyDocuments READ hasDirtyDocuments NOTIFY tabsChanged)
    Q_PROPERTY(QString currentDocumentId READ currentDocumentId NOTIFY currentChanged)
    Q_PROPERTY(QString currentProfileKey READ currentProfileKey NOTIFY documentMetadataChanged)

public:
    explicit DocumentManager(QObject *parent = nullptr);
    ~DocumentManager() override;

    int count() const { return static_cast<int>(m_docs.size()); }
    int currentIndex() const { return m_current; }
    void setCurrentIndex(int i);
    OtbmReader *current() const;
    QVariantList tabs() const;
    QVariantList recoveries() const { return m_recoveries; }
    int recoveryCount() const { return static_cast<int>(m_recoveries.size()); }
    bool hasDirtyDocuments() const;
    QString currentDocumentId() const;
    QString currentProfileKey() const;

    Q_INVOKABLE OtbmReader *newDocument();

    /** Closes the tab and discards its unsaved map and weather changes; the caller confirms that first. */
    Q_INVOKABLE bool closeDocument(int i);

    Q_INVOKABLE int indexOfPath(const QString &path) const;

    /** Sets the undo history length of every open map and of maps opened later. */
    Q_INVOKABLE void setUndoLimit(int limit);
    Q_INVOKABLE void configureAutosave(bool enabled, int intervalMinutes);
    Q_INVOKABLE bool autosaveNow();
    Q_INVOKABLE bool openRecoveryFolder();
    Q_INVOKABLE void discardRecoveries();
    Q_INVOKABLE bool adoptCurrentRecovery(const QString &recoveryId,
                                          const QString &originalPath);
    Q_INVOKABLE void setCurrentProfileKey(const QString &profileKey);
    void markCleanShutdown();

signals:
    void currentChanged();
    void tabsChanged();
    void recoveriesChanged();
    void autosaveCompleted(const QString &title);
    void autosaveFailed(const QString &title, const QString &error);
    void documentMetadataChanged();

private:
    void hookDocument(OtbmReader *doc);
    void initializeSession();
    void loadPreviousSession();
    void writeSession(bool cleanExit = false);
    void scheduleSessionWrite();
    friend class DocumentRecoveryTest;
    void autosaveDueDocument();
    void finishRecovery();
    void clearRecovery(OtbmReader *doc);
    static void removeRecoveryPath(const QString &path);
    QString recoveryDirectory() const;
    QString recoveryPath(const QString &id) const;
    void removeRecoveryFiles(const QString &id);
    QString documentId(OtbmReader *doc);

    struct ClaimedSession {
        QString path;
        std::unique_ptr<QLockFile> lock;
    };
    QString m_sessionPath;
    std::unique_ptr<QLockFile> m_sessionLock;
    std::vector<ClaimedSession> m_claimedSessions;
    QVector<OtbmReader *> m_docs;
    QHash<OtbmReader *, QString> m_documentIds;
    QHash<OtbmReader *, qint64> m_lastEditMs;
    QHash<OtbmReader *, qint64> m_lastRecoveryMs;
    QHash<OtbmReader *, QString> m_profileKeys;
    QVariantList m_recoveries;
    QElapsedTimer m_clock;
    QFutureWatcher<QString> m_recoveryWatcher;
    QPointer<OtbmReader> m_recoveryDocument;
    QHash<OtbmReader *, QString> m_recoveryPaths;
    QHash<OtbmReader *, quint64> m_recoveryEpochs;
    QHash<OtbmReader *, qint64> m_recoveryRetryAt;
    QSet<OtbmReader *> m_forcedRecovery;
    QString m_recoveryJobPath;
    quint64 m_recoveryJobEpoch = 0;
    qint64 m_recoveryCapturedAt = 0;
    int m_autosaveCursor = 0;
    bool m_recoveryRunning = false;
    bool m_closing = false;
    QTimer m_autosaveTimer;
    QTimer m_sessionWriteTimer;
    bool m_autosaveEnabled = true;
    int m_autosaveIntervalMinutes = 3;
    int m_undoLimit = 1000;
    bool m_shuttingDown = false;
    bool m_initializing = true;
    int m_current = 0;
};

#endif
