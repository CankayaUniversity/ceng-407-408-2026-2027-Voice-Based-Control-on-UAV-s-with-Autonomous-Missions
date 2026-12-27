#include "SttModelDownloader.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QStandardPaths>
#include <QtCore/QVariantMap>
#include <cmath>

#include "QGCFileDownload.h"
#include "QGCLoggingCategory.h"
#include "SttModelResolver.h"

QGC_LOGGING_CATEGORY(SttModelDownloaderLog, "VoiceCommand.SttModelDownloader")

namespace {

constexpr int kModelDownloadTimeoutMs = 60000;

QString formatLanguagesLabel(const QStringList& languages)
{
    QStringList upper;
    upper.reserve(languages.size());
    for (const QString& lang : languages) {
        upper.append(lang.toUpper());
    }
    return upper.join(QStringLiteral(" / "));
}

}  // namespace

SttModelDownloader::SttModelDownloader(QObject* parent) : QObject(parent)
{
    _loadCatalog();
}

SttModelDownloader::~SttModelDownloader()
{
    cancelDownload();
}

QString SttModelDownloader::installDirectory() const
{
    if (!_destinationOverride.isEmpty()) {
        return QDir::cleanPath(_destinationOverride);
    }
    const QString appLocalData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (appLocalData.isEmpty()) {
        return {};
    }
    return QDir::cleanPath(QDir(appLocalData).filePath(QStringLiteral("models/stt")));
}

int SttModelDownloader::downloadPercent() const
{
    return qBound(0, static_cast<int>(std::lround(_downloadProgress * 100.0)), 100);
}

QVariantList SttModelDownloader::catalog() const
{
    QVariantList result;
    result.reserve(_entries.size());

    for (const SttCatalogEntry& entry : _entries) {
        QVariantMap item;
        item.insert(QStringLiteral("id"), entry.id);
        item.insert(QStringLiteral("name"), entry.name);
        item.insert(QStringLiteral("tier"), entry.tier);
        item.insert(QStringLiteral("quantization"), entry.quantization.toUpper());
        item.insert(QStringLiteral("languages"), formatLanguagesLabel(entry.languages));
        item.insert(QStringLiteral("sizeMb"), entry.sizeMb);
        item.insert(QStringLiteral("recommended"), entry.recommended);
        item.insert(QStringLiteral("filename"), entry.filename);
        item.insert(QStringLiteral("installed"), _isModelInstalled(entry.filename));
        item.insert(QStringLiteral("downloading"), _isDownloading && _activeDownloadId == entry.id);
        result.append(item);
    }

    return result;
}

bool SttModelDownloader::downloadModel(const QString& modelId)
{
    if (_isDownloading) {
        _setLastError(tr("Another model download is already in progress."));
        return false;
    }

    const SttCatalogEntry* entry = _findEntry(modelId);
    if (!entry) {
        _setLastError(tr("Unknown speech model: %1").arg(modelId));
        return false;
    }

    const QString destDir = installDirectory();
    if (destDir.isEmpty() || !QDir().mkpath(destDir)) {
        _setLastError(tr("Could not create model directory: %1").arg(destDir));
        return false;
    }

    const QString finalPath = QDir(destDir).filePath(entry->filename);
    const QString partPath = finalPath + QStringLiteral(".part");
    QFile::remove(partPath);

    if (!_fileDownload) {
        _fileDownload = new QGCFileDownload(this);
        _fileDownload->setTimeout(kModelDownloadTimeoutMs);
        (void) connect(_fileDownload, &QGCFileDownload::progressChanged, this,
                       &SttModelDownloader::_onDownloadProgress);
        (void) connect(_fileDownload, &QGCFileDownload::finished, this, &SttModelDownloader::_onDownloadFinished);
    }

    _setLastError(QString());
    _cancelRequested = false;
    _isDownloading = true;
    _activeDownloadId = entry->id;
    _activeDownloadName = entry->name;
    _activePartPath = partPath;
    _activeFinalPath = finalPath;
    _downloadProgress = 0.0;

    emit downloadStateChanged();
    emit downloadProgressChanged();
    emit catalogChanged();

    _fileDownload->setOutputPath(partPath);
    if (!_fileDownload->start(entry->url)) {
        const QString err = _fileDownload->errorString().isEmpty()
                                ? tr("Failed to start download for %1.").arg(entry->name)
                                : _fileDownload->errorString();
        _resetActiveDownloadState();
        _setLastError(err);
        return false;
    }

    qCInfo(SttModelDownloaderLog) << "Started STT model download:" << entry->id << "->" << finalPath;
    return true;
}

void SttModelDownloader::cancelDownload()
{
    if (!_isDownloading) {
        return;
    }
    _cancelRequested = true;
    if (_fileDownload && _fileDownload->isRunning()) {
        _fileDownload->cancel();
    }
    if (!_activePartPath.isEmpty()) {
        QFile::remove(_activePartPath);
    }
    _resetActiveDownloadState();
}

void SttModelDownloader::refreshCatalogStatus()
{
    emit catalogChanged();
}

void SttModelDownloader::setCatalogSource(const QString& catalogPath)
{
    _catalogPath = catalogPath;
    _loadCatalog();
    emit catalogChanged();
}

void SttModelDownloader::setDestinationOverride(const QString& destDir)
{
    if (_destinationOverride == destDir) {
        return;
    }
    _destinationOverride = destDir;
    emit installDirectoryChanged();
    emit catalogChanged();
}

void SttModelDownloader::_onDownloadProgress(qreal progress)
{
    const qreal clamped = qBound(0.0, progress, 1.0);
    if (qFuzzyCompare(_downloadProgress + 1.0, clamped + 1.0)) {
        return;
    }
    _downloadProgress = clamped;
    emit downloadProgressChanged();
}

void SttModelDownloader::_onDownloadFinished(bool success, const QString& localPath, const QString& errorMessage)
{
    if (!_isDownloading) {
        return;
    }

    const QString downloadedId = _activeDownloadId;
    const QString partPath = !localPath.isEmpty() ? localPath : _activePartPath;
    const QString finalPath = _activeFinalPath;
    const bool wasCancelled = _cancelRequested;

    if (wasCancelled) {
        QFile::remove(partPath);
        _resetActiveDownloadState();
        return;
    }

    if (!success) {
        QFile::remove(partPath);
        const QString detail =
            errorMessage.isEmpty() ? tr("Check your internet connection and try again.") : errorMessage;
        _resetActiveDownloadState();
        _setLastError(tr("Download failed: %1").arg(detail));
        return;
    }

    QString finalizeError;
    if (!_finalizeAtomicFile(partPath, finalPath, finalizeError)) {
        QFile::remove(partPath);
        _resetActiveDownloadState();
        _setLastError(finalizeError);
        return;
    }

    _downloadProgress = 1.0;
    emit downloadProgressChanged();
    _resetActiveDownloadState();

    qCInfo(SttModelDownloaderLog) << "Installed STT model:" << downloadedId << "at" << finalPath;
    emit modelDownloaded(downloadedId, finalPath);
}

void SttModelDownloader::_loadCatalog()
{
    _entries.clear();

    QFile file(_catalogPath);
    if (!file.open(QIODevice::ReadOnly)) {
        qCWarning(SttModelDownloaderLog) << "Failed to open STT model catalog:" << _catalogPath;
        return;
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        qCWarning(SttModelDownloaderLog) << "Invalid STT model catalog JSON:" << parseError.errorString();
        return;
    }

    const QJsonArray models = doc.object().value(QStringLiteral("models")).toArray();
    for (const QJsonValue& value : models) {
        const QJsonObject obj = value.toObject();
        SttCatalogEntry entry;
        entry.id = obj.value(QStringLiteral("id")).toString().trimmed();
        entry.name = obj.value(QStringLiteral("name")).toString().trimmed();
        entry.tier = obj.value(QStringLiteral("tier")).toString().trimmed();
        entry.quantization = obj.value(QStringLiteral("quantization")).toString().trimmed();
        entry.sizeMb = obj.value(QStringLiteral("size_mb")).toInt(0);
        entry.recommended = obj.value(QStringLiteral("recommended")).toBool(false);
        entry.filename = obj.value(QStringLiteral("filename")).toString().trimmed();
        entry.url = obj.value(QStringLiteral("url")).toString().trimmed();

        const QJsonArray langs = obj.value(QStringLiteral("languages")).toArray();
        for (const QJsonValue& langVal : langs) {
            const QString lang = langVal.toString().trimmed();
            if (!lang.isEmpty()) {
                entry.languages.append(lang);
            }
        }

        if (!entry.id.isEmpty() && !entry.filename.isEmpty() && !entry.url.isEmpty()) {
            _entries.append(entry);
        }
    }
}

const SttCatalogEntry* SttModelDownloader::_findEntry(const QString& modelId) const
{
    for (const SttCatalogEntry& entry : _entries) {
        if (entry.id == modelId) {
            return &entry;
        }
    }
    return nullptr;
}

bool SttModelDownloader::_isModelInstalled(const QString& filename) const
{
    if (!_destinationOverride.isEmpty()) {
        const QFileInfo info(QDir(_destinationOverride).filePath(filename));
        return info.exists() && info.isFile() && info.size() > 0;
    }

    const QList<SttModelDescriptor> discovered = SttModelResolver::discoverModels();
    for (const SttModelDescriptor& desc : discovered) {
        if (desc.id.compare(filename, Qt::CaseInsensitive) == 0) {
            return true;
        }
    }
    return false;
}

void SttModelDownloader::_setLastError(const QString& error)
{
    if (_lastError == error) {
        return;
    }
    _lastError = error;
    emit lastErrorChanged();
}

void SttModelDownloader::_resetActiveDownloadState()
{
    _isDownloading = false;
    _cancelRequested = false;
    _activeDownloadId.clear();
    _activeDownloadName.clear();
    _activePartPath.clear();
    _activeFinalPath.clear();
    _downloadProgress = 0.0;

    emit downloadStateChanged();
    emit downloadProgressChanged();
    emit catalogChanged();
}

bool SttModelDownloader::_finalizeAtomicFile(const QString& partPath, const QString& finalPath, QString& errorOut) const
{
    const QFileInfo partInfo(partPath);
    if (!partInfo.exists() || partInfo.size() <= 0) {
        errorOut = tr("Downloaded model file is empty or missing.");
        return false;
    }

    if (QFile::exists(finalPath) && !QFile::remove(finalPath)) {
        errorOut = tr("Could not replace existing model file: %1").arg(finalPath);
        return false;
    }

    if (!QFile::rename(partPath, finalPath)) {
        errorOut = tr("Could not move downloaded model into place: %1").arg(finalPath);
        return false;
    }

    return true;
}
