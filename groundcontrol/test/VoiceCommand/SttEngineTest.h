#pragma once

#include "UnitTest.h"

class SttEngineTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testSttConfigResolvedThreadCount();
    void _testEngineFactoryInferType();
    void _testEngineFactoryCreate();
    void _testCTranslate2Model_data();
    void _testCTranslate2Model();
    void _testAutomaticModelSelection();
    void _testDynamicModelDiscovery();
    void _testModelResolverFiveStageCascade();
    void _testResolveConfigTurkishUpgrade();
    void _testInspectModelFileOrDirBoundary();
    void _testDiscoverModelsPrecedenceAndShadowing();
    void _testSttModelManager();
    void _testPcm16ToFloatConversion();
    void _testWhisperEngineLifecycleAndErrorHandling();
    void _testWhisperNoSpeechFiltering_data();
    void _testWhisperNoSpeechFiltering();
    void _testWhisperHallucinationFiltering_data();
    void _testWhisperHallucinationFiltering();
    void _testWhisperHallucinationDataset();
    void _testWhisperSegmentConfidenceAndJoin();
    void _testWhisperTranscriptionIfModelAvailable();
};
