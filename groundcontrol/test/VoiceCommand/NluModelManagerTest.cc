#include "NluModelManagerTest.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtTest/QSignalSpy>

#include "NLU/NluModelManager.h"
#include "SettingsManager.h"
#include "VoiceCommandSettings.h"

namespace {

bool writeNonEmptyFile(const QString& path, const QByteArray& content = QByteArrayLiteral("MODEL_DATA"))
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        return false;
    }
    const bool ok = f.write(content) == content.size();
    f.close();
    return ok;
}

}  // namespace

void NluModelManagerTest::_testDiscoveryAndBuiltInFallback()
{
    QTemporaryDir tempRoot;
    QVERIFY(tempRoot.isValid());
    const QDir dir(tempRoot.path());

    NluModelManager manager;
    manager.setSearchOverride(dir.absolutePath(), true);

    // Built-in DeterministicMatcher is always available even with empty models/nlu/
    QCOMPARE(manager.isModelAvailable(), true);
    QCOMPARE(manager.availableModels().size(), 1);
    QCOMPARE(manager.selectedModel(), NluModelResolver::deterministicModelId());
    QCOMPARE(manager.selectedModelIndex(), 0);
    QCOMPARE(manager.isSelectedModelBuiltIn(), true);

    QVERIFY(writeNonEmptyFile(dir.filePath(QStringLiteral("gliner2-base.onnx"))));
    QVERIFY(QDir().mkpath(dir.filePath(QStringLiteral("mt5-uav-ct2"))));
    QVERIFY(writeNonEmptyFile(dir.filePath(QStringLiteral("mt5-uav-ct2/model.bin"))));
    QVERIFY(writeNonEmptyFile(dir.filePath(QStringLiteral("qwen2.5-1.5b.gguf"))));

    QSignalSpy modelsSpy(&manager, &NluModelManager::availableModelsChanged);
    QSignalSpy selectedSpy(&manager, &NluModelManager::selectedModelChanged);
    manager.refreshModels();

    QCOMPARE(modelsSpy.count(), 1);
    QCOMPARE(manager.availableModels().size(), 4);

    manager.setSelectedModelIndex(2);
    QCOMPARE(manager.selectedModel(), QStringLiteral("mt5-uav-ct2"));
    QCOMPARE(manager.selectedModelIndex(), 2);
    QCOMPARE(manager.isSelectedModelBuiltIn(), false);
    QCOMPARE(selectedSpy.count(), 1);

    // Out-of-bounds index is ignored
    manager.setSelectedModelIndex(99);
    QCOMPARE(manager.selectedModelIndex(), 2);

    // Unknown model name falls back cleanly to index 0 (DeterministicMatcher)
    manager.setSelectedModel(QStringLiteral("removed-model.onnx"));
    QCOMPARE(manager.selectedModel(), NluModelResolver::deterministicModelId());
    QCOMPARE(manager.selectedModelIndex(), 0);
    QCOMPARE(manager.isSelectedModelBuiltIn(), true);
}

void NluModelManagerTest::_testFactPersistenceAndSync()
{
    QTemporaryDir tempRoot;
    QVERIFY(tempRoot.isValid());
    const QDir dir(tempRoot.path());
    QVERIFY(writeNonEmptyFile(dir.filePath(QStringLiteral("gliner2-en.onnx"))));

    VoiceCommandSettings* settings = SettingsManager::instance()->voiceCommandSettings();
    QVERIFY(settings != nullptr);
    const QVariant origModel = settings->nluSelectedModel()->rawValue();
    settings->nluSelectedModel()->setRawValue(QStringLiteral("deterministic"));

    NluModelManager manager;
    manager.setSearchOverride(dir.absolutePath(), true);
    manager.init(settings->nluSelectedModel());

    QCOMPARE(manager.selectedModel(), QStringLiteral("deterministic"));
    QCOMPARE(manager.selectedModelIndex(), 0);

    manager.setSelectedModelIndex(1);
    QCOMPARE(manager.selectedModel(), QStringLiteral("gliner2-en.onnx"));
    QCOMPARE(settings->nluSelectedModel()->rawValue().toString(), QStringLiteral("gliner2-en.onnx"));

    // Updating the Fact externally updates NluModelManager selection
    settings->nluSelectedModel()->setRawValue(QStringLiteral("deterministic"));
    QCOMPARE(manager.selectedModel(), QStringLiteral("deterministic"));
    QCOMPARE(manager.selectedModelIndex(), 0);

    settings->nluSelectedModel()->setRawValue(origModel);
}

void NluModelManagerTest::_testCurrentResolvedConfig()
{
    QTemporaryDir tempRoot;
    QVERIFY(tempRoot.isValid());
    const QDir dir(tempRoot.path());
    const QString onnxPath = dir.filePath(QStringLiteral("gliner2-tr.onnx"));
    QVERIFY(writeNonEmptyFile(onnxPath));

    NluModelManager manager;
    manager.setSearchOverride(dir.absolutePath(), true);

    const NluConfig builtInCfg = manager.currentResolvedConfig(0, false, 0.45f);
    QVERIFY(builtInCfg.modelPath.isEmpty());
    QCOMPARE(builtInCfg.language, QStringLiteral("en"));
    QCOMPARE(builtInCfg.useGpu, false);
    QCOMPARE(builtInCfg.confidenceThreshold, 0.45f);

    manager.setSelectedModel(QStringLiteral("gliner2-tr.onnx"));
    const NluConfig onnxCfg = manager.currentResolvedConfig(1, true, 0.75f);
    QCOMPARE(onnxCfg.modelPath, QFileInfo(onnxPath).absoluteFilePath());
    QCOMPARE(onnxCfg.language, QStringLiteral("tr"));
    QCOMPARE(onnxCfg.useGpu, true);
    QCOMPARE(onnxCfg.confidenceThreshold, 0.75f);
}

UT_REGISTER_TEST(NluModelManagerTest, TestLabel::Unit, TestLabel::Utilities)
