#include "SttModelDownloaderTest.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTemporaryDir>
#include <QtCore/QUrl>
#include <QtTest/QSignalSpy>

#include "STT/SttModelDownloader.h"

void SttModelDownloaderTest::_testDefaultCatalogLoads()
{
    SttModelDownloader downloader;
    const QVariantList items = downloader.catalog();
    QVERIFY(items.size() >= 10);

    bool foundSmallQ5 = false;
    bool foundTurkish = false;
    for (const QVariant& itemVar : items) {
        const QVariantMap item = itemVar.toMap();
        QVERIFY(!item.value(QStringLiteral("id")).toString().isEmpty());
        QVERIFY(!item.value(QStringLiteral("filename")).toString().isEmpty());
        QVERIFY(item.value(QStringLiteral("sizeMb")).toInt() > 0);
        if (item.value(QStringLiteral("id")).toString() == QStringLiteral("whisper-small-q5_1")) {
            foundSmallQ5 = true;
            QVERIFY(item.value(QStringLiteral("recommended")).toBool());
        }
        if (item.value(QStringLiteral("id")).toString().contains(QStringLiteral("turkish"))) {
            foundTurkish = true;
        }
    }

    QVERIFY(foundSmallQ5);
    QVERIFY(foundTurkish);
}

void SttModelDownloaderTest::_testLocalFileDownloadAndInstalledState()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString sourceModelPath = tempDir.filePath(QStringLiteral("source-whisper.bin"));
    QFile sourceFile(sourceModelPath);
    QVERIFY(sourceFile.open(QIODevice::WriteOnly));
    const QByteArray payload(4096, 'W');
    QCOMPARE(sourceFile.write(payload), payload.size());
    sourceFile.close();

    QJsonObject entry;
    entry.insert(QStringLiteral("id"), QStringLiteral("test-whisper-small"));
    entry.insert(QStringLiteral("name"), QStringLiteral("Test Whisper Small"));
    entry.insert(QStringLiteral("tier"), QStringLiteral("small"));
    entry.insert(QStringLiteral("quantization"), QStringLiteral("q5_1"));
    entry.insert(QStringLiteral("languages"), QJsonArray{QStringLiteral("en"), QStringLiteral("tr")});
    entry.insert(QStringLiteral("size_mb"), 1);
    entry.insert(QStringLiteral("recommended"), true);
    entry.insert(QStringLiteral("filename"), QStringLiteral("ggml-test-small.bin"));
    entry.insert(QStringLiteral("url"), QUrl::fromLocalFile(sourceModelPath).toString());

    QJsonObject root;
    root.insert(QStringLiteral("schema_version"), 1);
    root.insert(QStringLiteral("models"), QJsonArray{entry});

    const QString catalogPath = tempDir.filePath(QStringLiteral("catalog.json"));
    QFile catalogFile(catalogPath);
    QVERIFY(catalogFile.open(QIODevice::WriteOnly));
    catalogFile.write(QJsonDocument(root).toJson());
    catalogFile.close();

    const QString destDir = tempDir.filePath(QStringLiteral("installed"));

    SttModelDownloader downloader;
    downloader.setDestinationOverride(destDir);
    downloader.setCatalogSource(catalogPath);

    QCOMPARE(downloader.catalog().size(), 1);
    QCOMPARE(downloader.catalog().first().toMap().value(QStringLiteral("installed")).toBool(), false);

    QSignalSpy downloadedSpy(&downloader, &SttModelDownloader::modelDownloaded);
    QVERIFY(downloader.downloadModel(QStringLiteral("test-whisper-small")));
    QTRY_COMPARE_WITH_TIMEOUT(downloadedSpy.count(), 1, 5000);

    QVERIFY(!downloader.isDownloading());
    QVERIFY(downloader.lastError().isEmpty());

    const QString expectedFile = QDir(destDir).filePath(QStringLiteral("ggml-test-small.bin"));
    QVERIFY(QFile::exists(expectedFile));
    QVERIFY(!QFile::exists(expectedFile + QStringLiteral(".part")));
    QCOMPARE(QFileInfo(expectedFile).size(), payload.size());
    QCOMPARE(downloader.catalog().first().toMap().value(QStringLiteral("installed")).toBool(), true);
}

void SttModelDownloaderTest::_testUnknownModelIdSetsError()
{
    SttModelDownloader downloader;
    QVERIFY(!downloader.downloadModel(QStringLiteral("nonexistent-model-id")));
    QVERIFY(!downloader.lastError().isEmpty());
    QVERIFY(!downloader.isDownloading());
}

UT_REGISTER_TEST(SttModelDownloaderTest, TestLabel::Unit, TestLabel::Utilities)
