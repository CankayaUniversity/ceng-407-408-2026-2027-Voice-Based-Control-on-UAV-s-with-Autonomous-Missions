#include "TrackingModelResolverTest.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtTest/QTest>

#include "TrackingModelResolver.h"

namespace {

bool writeFile(const QString& path, const QByteArray& content)
{
    QFile file(path);
    return QDir().mkpath(QFileInfo(path).path()) && file.open(QIODevice::WriteOnly) &&
           file.write(content) == content.size();
}

}  // namespace

void TrackingModelResolverTest::_testFindsModelAndLabels()
{
    const QTemporaryDir directory;
    QVERIFY(writeFile(directory.filePath(QStringLiteral("yolo11n.v2.onnx")), "model"));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("yolo11n.v2.labels.txt")), "person\ntraffic light\n"));

    TrackingModel model;
    QString errorString = QStringLiteral("stale");
    QVERIFY2(TrackingModelResolver::resolve({directory.path()}, model, errorString), qPrintable(errorString));
    QCOMPARE(model.modelPath, QFileInfo(directory.filePath(QStringLiteral("yolo11n.v2.onnx"))).absoluteFilePath());
    QCOMPARE(model.labels, QStringList({QStringLiteral("person"), QStringLiteral("traffic light")}));
    QVERIFY(errorString.isEmpty());
}

void TrackingModelResolverTest::_testDirectoryPriority()
{
    const QTemporaryDir root;
    for (const QString& name : {QStringLiteral("low/a"), QStringLiteral("high/c"), QStringLiteral("high/b")}) {
        QVERIFY(writeFile(root.filePath(name + QStringLiteral(".onnx")), "model"));
        QVERIFY(writeFile(root.filePath(name + QStringLiteral(".labels.txt")), name.toUtf8()));
    }

    TrackingModel model;
    QString errorString;
    const QStringList directories = {root.filePath(QStringLiteral("missing")), root.filePath(QStringLiteral("high")),
                                     root.filePath(QStringLiteral("low"))};
    QVERIFY2(TrackingModelResolver::resolve(directories, model, errorString), qPrintable(errorString));
    QCOMPARE(model.labels, QStringList(QStringLiteral("high/b")));
}

void TrackingModelResolverTest::_testNoModel()
{
    const QTemporaryDir directory;
    QVERIFY(writeFile(directory.filePath(QStringLiteral("yolo11n.labels.txt")), "person\n"));

    TrackingModel model;
    QString errorString;
    QVERIFY(!TrackingModelResolver::resolve({directory.path()}, model, errorString));
    QVERIFY(errorString.contains(directory.path()));
    QVERIFY(model.modelPath.isEmpty());

    QVERIFY(!TrackingModelResolver::resolve({}, model, errorString));
    QVERIFY(!errorString.isEmpty());
}

void TrackingModelResolverTest::_testBrokenModelIsNotSkipped()
{
    const QTemporaryDir root;
    QVERIFY(writeFile(root.filePath(QStringLiteral("high/broken.onnx")), "model"));
    QVERIFY(writeFile(root.filePath(QStringLiteral("low/good.onnx")), "model"));
    QVERIFY(writeFile(root.filePath(QStringLiteral("low/good.labels.txt")), "person\n"));

    TrackingModel model;
    QString errorString;
    const QStringList directories = {root.filePath(QStringLiteral("high")), root.filePath(QStringLiteral("low"))};
    QVERIFY(!TrackingModelResolver::resolve(directories, model, errorString));
    QVERIFY(errorString.contains(QStringLiteral("broken.labels.txt")));
    QVERIFY(model.modelPath.endsWith(QStringLiteral("broken.onnx")));
    QVERIFY(model.labels.isEmpty());
}

void TrackingModelResolverTest::_testLabelFile_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<QStringList>("expected");  // empty if the file must be rejected
    QTest::addColumn<QString>("expectedError");

    const QStringList labels = {QStringLiteral("person"), QStringLiteral("car")};
    QTest::newRow("no-final-newline") << QByteArray("person\ncar") << labels << QString();
    QTest::newRow("windows-line-endings") << QByteArray("person\r\ncar\r\n") << labels << QString();
    QTest::newRow("surrounding-spaces") << QByteArray("  person \n\tcar\n") << labels << QString();
    QTest::newRow("trailing-blank-lines") << QByteArray("person\ncar\n\n \n") << labels << QString();
    QTest::newRow("empty") << QByteArray() << QStringList() << QStringLiteral("is empty");
    QTest::newRow("only-blank-lines") << QByteArray("\n\n") << QStringList() << QStringLiteral("is empty");
    QTest::newRow("blank-line-inside") << QByteArray("person\n\ncar\n") << QStringList() << QStringLiteral("line 2");
}

void TrackingModelResolverTest::_testLabelFile()
{
    QFETCH(QByteArray, content);
    QFETCH(QStringList, expected);
    QFETCH(QString, expectedError);

    const QTemporaryDir directory;
    QVERIFY(writeFile(directory.filePath(QStringLiteral("model.onnx")), "model"));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("model.labels.txt")), content));

    TrackingModel model;
    QString errorString;
    QCOMPARE(TrackingModelResolver::resolve({directory.path()}, model, errorString), !expected.isEmpty());
    QCOMPARE(model.labels, expected);
    QVERIFY2(errorString.contains(expectedError), qPrintable(errorString));
}

void TrackingModelResolverTest::_testSearchDirectories()
{
    const QByteArray previous = qgetenv("QGC_TRACKING_MODEL_DIR");
    const auto restore = qScopeGuard([&previous]() {
        if (previous.isNull()) {
            qunsetenv("QGC_TRACKING_MODEL_DIR");
        } else {
            qputenv("QGC_TRACKING_MODEL_DIR", previous);
        }
    });

    qputenv("QGC_TRACKING_MODEL_DIR", "/custom/models/");
    QStringList directories = TrackingModelResolver::searchDirectories();
    QCOMPARE(directories.at(0), QStringLiteral("/custom/models"));
    QCOMPARE(directories.at(1), QCoreApplication::applicationDirPath() + QStringLiteral("/models/tracking"));
    QCOMPARE(directories.removeDuplicates(), 0);

    qunsetenv("QGC_TRACKING_MODEL_DIR");
    QCOMPARE(TrackingModelResolver::searchDirectories().first(),
             QCoreApplication::applicationDirPath() + QStringLiteral("/models/tracking"));
}

UT_REGISTER_TEST_LIGHTWEIGHT(TrackingModelResolverTest, TestLabel::Unit, TestLabel::Utilities)
