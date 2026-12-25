#include "backend.h"
#include "groundbrushexport.h"
#include "wallbrushexport.h"
#include "brushpngexport.h"
#include "obdexport.h"
#include "doodadimage.h"
#include "objecteditor/editorbackend.h"

#include <QDir>
#include <QFileInfo>
#include <QImageWriter>
#include <QSaveFile>
#include <QStandardPaths>
#include <QCoreApplication>
#include <QTemporaryFile>

Backend *Backend::s_instance = nullptr;

Backend::Backend(QObject *parent)
    : QObject(parent), m_aiConnection(&m_brushStore, &m_tilesetStore), m_updateService(&m_docMgr), m_workTimer(&m_docMgr),
      m_activity(&m_docMgr), m_tileMapGen(this)
{
    Q_ASSERT(!s_instance);
    s_instance = this;
    m_clientLoader = new ClientLoadService(this);
    m_objectEditor = new ObjectEditor::EditorBackend(this);
    m_aiSpriteStudio.setImageResolver([this](const QString &id) { return m_objectEditor->image(id); });
    m_otbReader.setDatReader(&m_datReader);
    m_otbReader.setItemsXml(&m_itemsXml);
    m_tilesetStore.setItemSource(&m_otbReader);
    connect(&m_docMgr, &DocumentManager::currentChanged,
            this, &Backend::otbmReaderChanged);
}

Backend::~Backend()
{
    // Cancel detached work before the model members are destroyed.
    delete m_clientLoader;
    m_clientLoader = nullptr;
    s_instance = nullptr;
}

QObject *Backend::objectEditor() const
{
    return m_objectEditor;
}

QString Backend::openObjectEditor()
{
    const QVariantMap client = m_clientLoader->activeClient();
    if (client.isEmpty()) return tr("Load a client profile before editing objects.");
    if (client.value("appearance").toBool())
        return tr("Tibia 13+ appearances cannot be edited yet; choose a DAT/SPR client.");
    const QVariantMap paths = client.value("paths").toMap();
    const QString datPath = paths.value("dat").toString();
    const QString otbPath = paths.value("otb").toString();
    const QString serverFolder = otbPath.isEmpty() ? QString() : QFileInfo(otbPath).absolutePath();
    const QString clientFolder = QFileInfo(datPath).absolutePath();
    if (m_objectEditor->loaded() && QDir(m_objectEditor->folder()) == QDir(clientFolder)) return {};
    if (m_objectEditor->loaded() && m_objectEditor->dirty())
        return tr("Compile the object changes of %1 before editing the newly loaded client.")
            .arg(QDir::toNativeSeparators(m_objectEditor->folder()));
    if (!m_objectEditor->openFolder(
            clientFolder, client.value("version").toInt(), client.value("alpha").toBool(), serverFolder))
        return m_objectEditor->status();
    return {};
}

Backend *Backend::create(QQmlEngine *engine, QJSEngine *scriptEngine)
{
    Q_UNUSED(scriptEngine)
    Q_ASSERT(s_instance);
    Q_ASSERT(engine->thread() == s_instance->thread());
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

QUrl Backend::spriteExportUrl(int serverId) const
{
    const QDir downloads(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    return QUrl::fromLocalFile(downloads.filePath(QStringLiteral("sprite-%1.png").arg(serverId)));
}

QString Backend::exportSprite(int serverId, const QUrl &destination, bool doodad)
{
    if (!destination.isLocalFile() || destination.toLocalFile().isEmpty())
        return tr("Choose a local PNG file to export the sprite.");

    const int clientId = m_otbReader.clientIdForServerId(serverId);
    QImage image = m_sprReader.preloadedItemImage(clientId);
    const QString name = doodad ? m_brushStore.doodadBrushForServerId(serverId) : QString();
    if (!name.isEmpty()) {
        const auto result = DoodadImage::compose(m_brushStore.doodadPreviewTiles(name),
            [this](int id) {
                return m_datReader.itemByClientId(m_otbReader.clientIdForServerId(id));
            }, [this](quint32 id) {
                const auto sprite = m_sprReader.loadSprite(id);
                return sprite ? sprite->image : QImage();
            });
        if (!result.error.isEmpty()) return result.error;
        image = result.image;
    }
    if (image.isNull())
        return tr("No sprite image is available for item %1.").arg(serverId);

    QSaveFile file(destination.toLocalFile());
    if (!file.open(QIODevice::WriteOnly))
        return tr("Could not save the sprite: %1").arg(file.errorString());

    QImageWriter writer(&file, "PNG");
    if (!writer.write(image))
        return tr("Could not encode the sprite as PNG: %1").arg(writer.errorString());
    if (!file.commit())
        return tr("Could not save the sprite: %1").arg(file.errorString());
    return {};
}

QString Backend::exportGroundBrush(const QVariantList &cells, const QUrl &destination)
{
    return GroundBrushExport::save(cells, destination, [this](int serverId, int variation) {
        const auto *item = m_datReader.itemByClientId(m_otbReader.clientIdForServerId(serverId));
        return item ? m_sprReader.itemPatternImage(*item, variation) : QImage();
    });
}

QString Backend::exportWallBrush(const QVariantList &cells, const QUrl &destination)
{
    return WallBrushExport::save(cells, destination, [this](int serverId) {
        const auto *item = m_datReader.itemByClientId(m_otbReader.clientIdForServerId(serverId));
        return item ? m_sprReader.itemPatternImage(*item, 0) : QImage();
    });
}

QString Backend::exportGroundBrushes(const QVariantList &brushes, const QUrl &destination)
{
    return BrushPngExport::saveArchive(brushes, destination,
        [this](const QVariantList &cells, QIODevice *output) {
            return GroundBrushExport::write(cells, output, [this](int serverId, int variation) {
                const auto *item = m_datReader.itemByClientId(m_otbReader.clientIdForServerId(serverId));
                return item ? m_sprReader.itemPatternImage(*item, variation) : QImage();
            });
        });
}

QString Backend::exportWallBrushes(const QVariantList &brushes, const QUrl &destination)
{
    return BrushPngExport::saveArchive(brushes, destination,
        [this](const QVariantList &cells, QIODevice *output) {
            return WallBrushExport::write(cells, output, [this](int serverId) {
                const auto *item = m_datReader.itemByClientId(m_otbReader.clientIdForServerId(serverId));
                return item ? m_sprReader.itemPatternImage(*item, 0) : QImage();
            });
        });
}

QString Backend::previewScreenshotPath() const
{
    QStringList folders;
    const QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (!pictures.isEmpty()) folders << pictures + QStringLiteral("/DME Screenshots");
    folders << QCoreApplication::applicationDirPath() + QStringLiteral("/Screenshots");
    const QString localData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (!localData.isEmpty()) folders << localData + QStringLiteral("/Screenshots");
    const QString stem = QStringLiteral("DME-Preview-")
        + QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd_HH-mm-ss-zzz"));
    for (const QString &folder : folders) {
        if (!QDir().mkpath(folder)) continue;
        QDir directory(folder);
        // A known folder may exist but still reject writes (redirected Pictures,
        // protected folders or portable installations in read-only locations).
        QTemporaryFile probe(directory.filePath(QStringLiteral(".dme-write-XXXXXX")));
        if (!probe.open()) continue;
        QString path = directory.filePath(stem + QStringLiteral(".png"));
        for (int suffix = 1; QFileInfo::exists(path); ++suffix)
            path = directory.filePath(stem + QStringLiteral("-%1.png").arg(suffix));
        return path;
    }
    return {};
}

QUrl Backend::obdExportUrl(int serverId) const
{
    const QDir downloads(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    return QUrl::fromLocalFile(downloads.filePath(QStringLiteral("item-%1-%2-v2.obd")
        .arg(serverId).arg(m_datReader.clientVersion())));
}

QString Backend::exportObd(int serverId, const QUrl &destination)
{
    return ObdExport::save(m_datReader, m_sprReader, m_otbReader.clientIdForServerId(serverId), destination);
}
