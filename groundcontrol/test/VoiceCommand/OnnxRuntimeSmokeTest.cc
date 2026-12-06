#include "OnnxRuntimeSmokeTest.h"

#include <QtCore/QRegularExpression>
#include <QtTest/QTest>
#include <array>
#include <cstdint>
#include <vector>

#include "Runtime/OnnxRuntimeHelper.h"

namespace {

// Minimal valid ONNX ModelProto (IR v7, opset 13): float[N] "x" -> Identity -> float[N] "y".
constexpr std::array<uint8_t, 78> kMinimalIdentityModel = {
    0x08, 0x07, 0x3A, 0x46, 0x0A, 0x10, 0x0A, 0x01, 0x78, 0x12, 0x01, 0x79, 0x22, 0x08, 0x49, 0x64,
    0x65, 0x6E, 0x74, 0x69, 0x74, 0x79, 0x12, 0x0E, 0x69, 0x64, 0x65, 0x6E, 0x74, 0x69, 0x74, 0x79,
    0x5F, 0x67, 0x72, 0x61, 0x70, 0x68, 0x5A, 0x10, 0x0A, 0x01, 0x78, 0x12, 0x0B, 0x0A, 0x09, 0x08,
    0x01, 0x12, 0x05, 0x0A, 0x03, 0x12, 0x01, 0x4E, 0x62, 0x10, 0x0A, 0x01, 0x79, 0x12, 0x0B, 0x0A,
    0x09, 0x08, 0x01, 0x12, 0x05, 0x0A, 0x03, 0x12, 0x01, 0x4E, 0x42, 0x02, 0x10, 0x0D,
};

void runIdentityRoundTrip(Ort::Env& env, Ort::SessionOptions& options)
{
    Ort::Session session(env, kMinimalIdentityModel.data(), kMinimalIdentityModel.size(), options);
    QCOMPARE(session.GetInputCount(), size_t{1});
    QCOMPARE(session.GetOutputCount(), size_t{1});

    Ort::MemoryInfo memInfo = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    std::vector<float> inputData = {1.5f, -2.25f, 3.75f};
    const std::array<int64_t, 1> inputShape = {static_cast<int64_t>(inputData.size())};
    Ort::Value inputTensor = Ort::Value::CreateTensor<float>(memInfo, inputData.data(), inputData.size(),
                                                             inputShape.data(), inputShape.size());

    const char* inputNames[] = {"x"};
    const char* outputNames[] = {"y"};
    std::vector<Ort::Value> outputs =
        session.Run(Ort::RunOptions{nullptr}, inputNames, &inputTensor, 1, outputNames, 1);

    QCOMPARE(outputs.size(), size_t{1});
    QVERIFY(outputs.front().IsTensor());
    const auto typeInfo = outputs.front().GetTensorTypeAndShapeInfo();
    QCOMPARE(typeInfo.GetElementCount(), inputData.size());

    const float* outputData = outputs.front().GetTensorData<float>();
    for (size_t i = 0; i < inputData.size(); ++i) {
        QCOMPARE(outputData[i], inputData[i]);
    }
}

}  // namespace

void OnnxRuntimeSmokeTest::_testOrtEnvAndProviders()
{
    Ort::Env env(ORT_LOGGING_LEVEL_WARNING, "QgcOrtSmokeTest");
    QVERIFY(static_cast<OrtEnv*>(env) != nullptr);

    const QString version = OnnxRuntimeHelper::runtimeVersion();
    QVERIFY(!version.isEmpty());

    const QStringList providers = OnnxRuntimeHelper::availableExecutionProviders();
    QVERIFY(providers.contains(QStringLiteral("CPUExecutionProvider")));
}

void OnnxRuntimeSmokeTest::_testOrtSessionCreationAndInference()
{
    Ort::Env env(ORT_LOGGING_LEVEL_WARNING, "QgcOrtSmokeTest");
    QString activeProvider;
    Ort::SessionOptions options = OnnxRuntimeHelper::createSessionOptions(2, false, &activeProvider);
    QCOMPARE(activeProvider, QStringLiteral("CPUExecutionProvider"));

    runIdentityRoundTrip(env, options);
}

void OnnxRuntimeSmokeTest::_testGpuRequestFallbackToCpu()
{
    ignoreLogMessage("VoiceCommand.OnnxRuntimeHelper", QtWarningMsg,
                     QRegularExpression(QStringLiteral("GPU acceleration requested|Failed to enable")));

    Ort::Env env(ORT_LOGGING_LEVEL_WARNING, "QgcOrtSmokeTest");
    QString activeProvider;
    Ort::SessionOptions options = OnnxRuntimeHelper::createSessionOptions(2, true, &activeProvider);
    QVERIFY(!activeProvider.isEmpty());

    runIdentityRoundTrip(env, options);
}

UT_REGISTER_TEST(OnnxRuntimeSmokeTest, TestLabel::Unit, TestLabel::Utilities)
