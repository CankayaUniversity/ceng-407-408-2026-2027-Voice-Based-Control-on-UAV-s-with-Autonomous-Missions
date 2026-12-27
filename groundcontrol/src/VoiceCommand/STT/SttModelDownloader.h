#pragma once

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVariantList>
#include <QtQmlIntegration/QtQmlIntegration>

class QGCFileDownload;

struct SttCatalogEntry
{
    QString id;
    QString name;
    QString tier;
    QString quantization;
    QStringList languages;
    int sizeMb = 0;
    bool recommended = false;
    QString filename;
    QString url;
};

/// \brief Manages the recommended Whisper STT model catalog and in-app downloads
/// from HuggingFace into SttModelResolver's AppLocalDataLocation/models/stt directory.
class SttModelDownloader : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(SttModelDownloader)
    QML_ELEMENT
    QML_UNCREATABLE("")

    Q_PROPERTY(QVariantList catalog READ catalog NOTIFY catalogChanged)
    Q_PROPERTY(bool isDownloading READ isDownloading NOTIFY downloadStateChanged)
    Q_PROPERTY(QString activeDownloadId READ activeDownloadId NOTIFY downloadStateChanged)
    Q_PROPERTY(QString activeDownloadName READ activeDownloadName NOTIFY downloadStateChanged)
    Q_PROPERTY(qreal downloadProgress READ downloadProgress NOTIFY downloadProgressChanged)
    Q_PROPERTY(int downloadPercent READ downloadPercent NOTIFY downloadProgressChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    Q_PROPERTY(QString installDirectory READ installDirectory NOTIFY installDirectoryChanged)

public:
    explicit SttModelDownloader(QObject* parent = nullptr);
    ~SttModelDownloader() override;

    QVariantList catalog() const;

    bool isDownloading() const { return _isDownloading; }

    QString activeDownloadId() const { return _activeDownloadId; }

    QString activeDownloadName() const { return _activeDownloadName; }

    qreal downloadProgress() const { return _downloadProgress; }

    int downloadPercent() const;

    QString lastError() const { return _lastError; }

    QString installDirectory() const;

    Q_INVOKABLE bool downloadModel(const QString& modelId);
    Q_INVOKABLE void cancelDownload();
    Q_INVOKABLE void refreshCatalogStatus();

    /// Test helpers to isolate catalog JSON and destination directory.
    void setCatalogSource(const QString& catalogPath);
    void setDestinationOverride(const QString& destDir);

signals:
    void catalogChanged();
    void downloadStateChanged();
    void downloadProgressChanged();
    void lastErrorChanged();
    void installDirectoryChanged();
    void modelDownloaded(const QString& modelId, const QString& filePath);

private slots:
    void _onDownloadProgress(qreal progress);
    void _onDownloadFinished(bool success, const QString& localPath, const QString& errorMessage);

private:
    void _loadCatalog();
    const SttCatalogEntry* _findEntry(const QString& modelId) const;
    bool _isModelInstalled(const QString& filename) const;
    void _setLastError(const QString& error);
    void _resetActiveDownloadState();
    bool _finalizeAtomicFile(const QString& partPath, const QString& finalPath, QString& errorOut) const;

    QString _catalogPath = QStringLiteral(":/res/stt_models.json");
    QString _destinationOverride;
    QList<SttCatalogEntry> _entries;

    QGCFileDownload* _fileDownload = nullptr;
    bool _isDownloading = false;
    bool _cancelRequested = false;
    QString _activeDownloadId;
    QString _activeDownloadName;
    QString _activePartPath;
    QString _activeFinalPath;
    qreal _downloadProgress = 0.0;
    QString _lastError;
};
