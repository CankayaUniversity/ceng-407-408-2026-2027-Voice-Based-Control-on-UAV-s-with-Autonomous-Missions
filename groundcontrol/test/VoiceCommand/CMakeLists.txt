# ============================================================================
# Voice Command Unit Tests
# ============================================================================

target_sources(${CMAKE_PROJECT_NAME}
    PRIVATE
        DeterministicMatcherTest.cc
        DeterministicMatcherTest.h
        Gliner2PostProcessorTest.cc
        Gliner2PostProcessorTest.h
        GlinerTokenizerTest.cc
        GlinerTokenizerTest.h
        GoalExpanderTest.cc
        GoalExpanderTest.h
        MissionIntentTest.cc
        MissionIntentTest.h
        NluModelManagerTest.cc
        NluModelManagerTest.h
        NluParserInfrastructureTest.cc
        NluParserInfrastructureTest.h
        SttEngineTest.cc
        SttEngineTest.h
        VoiceCommandInterfaceTest.cc
        VoiceCommandInterfaceTest.h
        VoiceCommandLayersTest.cc
        VoiceCommandLayersTest.h
        VoiceCommandManagerTest.cc
        VoiceCommandManagerTest.h
        VoiceCommandQueueRunnerTest.cc
        VoiceCommandQueueRunnerTest.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test(SttEngineTest LABELS Unit Utilities)
add_qgc_test(MissionIntentTest LABELS Unit Utilities)
add_qgc_test(GoalExpanderTest LABELS Unit Utilities)
add_qgc_test(DeterministicMatcherTest LABELS Unit Utilities)
add_qgc_test(GlinerTokenizerTest LABELS Unit Utilities)
add_qgc_test(Gliner2PostProcessorTest LABELS Unit Utilities)
add_qgc_test(NluModelManagerTest LABELS Unit Utilities)
add_qgc_test(NluParserInfrastructureTest LABELS Unit Utilities)
add_qgc_test(VoiceCommandInterfaceTest LABELS Unit Vehicle)
add_qgc_test(VoiceCommandLayersTest LABELS Unit Utilities)
add_qgc_test(VoiceCommandManagerTest LABELS Unit Utilities)
add_qgc_test(VoiceCommandQueueRunnerTest LABELS Integration Vehicle)

if(QGC_ENABLE_ONNXRUNTIME)
    target_sources(${CMAKE_PROJECT_NAME}
        PRIVATE
            OnnxRuntimeSmokeTest.cc
            OnnxRuntimeSmokeTest.h
    )
    
    add_qgc_test(OnnxRuntimeSmokeTest LABELS Unit Utilities)
endif()

if(QGC_ENABLE_NLU_ONNX)
    target_sources(${CMAKE_PROJECT_NAME}
        PRIVATE
            Gliner2IntentParserTest.cc
            Gliner2IntentParserTest.h
    )

    add_qgc_test(Gliner2IntentParserTest LABELS Unit Utilities)
endif()

if(QGC_ENABLE_STT_ONNX)
    target_sources(${CMAKE_PROJECT_NAME}
        PRIVATE
            OnnxSttEngineTest.cc
            OnnxSttEngineTest.h
    )

    add_qgc_test(OnnxSttEngineTest LABELS Unit Utilities)
endif()
