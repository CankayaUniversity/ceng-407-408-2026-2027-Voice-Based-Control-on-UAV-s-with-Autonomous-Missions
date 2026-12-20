# ============================================================================
# Voice Command Module
# Coordinator for audio ingestion, PTT lifecycle, STT, and command execution
# ============================================================================

target_sources(${CMAKE_PROJECT_NAME}
    PRIVATE
        Commands/ArmCommand.cc
        Commands/ArmCommand.h
        Commands/ChangeAltitudeCommand.cc
        Commands/ChangeAltitudeCommand.h
        Commands/ChangeHeadingCommand.cc
        Commands/ChangeHeadingCommand.h
        Commands/CommandRegistry.cc
        Commands/CommandRegistry.h
        Commands/Commands.cc
        Commands/Commands.h
        Commands/DisarmCommand.cc
        Commands/DisarmCommand.h
        Commands/EmergencyStopCommand.cc
        Commands/EmergencyStopCommand.h
        Commands/HoldCommand.cc
        Commands/HoldCommand.h
        Commands/LandCommand.cc
        Commands/LandCommand.h
        Commands/MoveCommand.cc
        Commands/MoveCommand.h
        Commands/ReturnToLaunchCommand.cc
        Commands/ReturnToLaunchCommand.h
        Commands/TakeoffCommand.cc
        Commands/TakeoffCommand.h
        Commands/VoiceCommandFactory.cc
        Commands/VoiceCommandFactory.h
        Commands/VoiceCommandInterface.cc
        Commands/VoiceCommandInterface.h
        NLU/DeterministicMatcher.cc
        NLU/DeterministicMatcher.h
        NLU/Gliner2PostProcessor.cc
        NLU/Gliner2PostProcessor.h
        NLU/GlinerTokenizer.cc
        NLU/GlinerTokenizer.h
        NLU/GoalExpander.cc
        NLU/GoalExpander.h
        NLU/IntentParserFactory.cc
        NLU/IntentParserFactory.h
        NLU/IntentParserInterface.h
        NLU/NluModelManager.cc
        NLU/NluModelManager.h
        NLU/NluModelResolver.cc
        NLU/NluModelResolver.h
        NLU/NluService.cc
        NLU/NluService.h
        NLU/NluWorker.cc
        NLU/NluWorker.h
        NLU/SlotNormalizer.cc
        NLU/SlotNormalizer.h
        ConfirmationQueue.cc
        ConfirmationQueue.h
        Execution/VoiceCommandExecutor.cc
        Execution/VoiceCommandExecutor.h
        MissionIntent.cc
        MissionIntent.h
        PttShortcutHandler.cc
        PttShortcutHandler.h
        STT/SpeechToTextInterface.h
        STT/SttEngineFactory.cc
        STT/SttEngineFactory.h
        STT/SttModelManager.cc
        STT/SttModelManager.h
        STT/SttModelResolver.cc
        STT/SttModelResolver.h
        STT/SttService.cc
        STT/SttService.h
        STT/SttWorker.cc
        STT/SttWorker.h
        VehicleStateSnapshot.h
        VoiceCommandManager.cc
        VoiceCommandManager.h
        VoiceCommandQueueRunner.cc
        VoiceCommandQueueRunner.h
        STT/WhisperEngine.cc
        STT/WhisperEngine.h
)

target_include_directories(${CMAKE_PROJECT_NAME}
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
)

file(MAKE_DIRECTORY "${CMAKE_SOURCE_DIR}/models/stt")
target_compile_definitions(${CMAKE_PROJECT_NAME}
    PRIVATE
        QGC_STT_SOURCE_MODEL_DIR="${CMAKE_SOURCE_DIR}/models/stt"
)

file(MAKE_DIRECTORY "${CMAKE_SOURCE_DIR}/models/nlu")
target_compile_definitions(${CMAKE_PROJECT_NAME}
    PRIVATE
        QGC_NLU_SOURCE_MODEL_DIR="${CMAKE_SOURCE_DIR}/models/nlu"
)

include(QGCWhisper)

target_link_libraries(${CMAKE_PROJECT_NAME}
    PRIVATE
        QGC::Whisper
)

if(QGC_ENABLE_ONNXRUNTIME)
    include(QGCOnnxRuntime)

    target_sources(${CMAKE_PROJECT_NAME}
        PRIVATE
            Runtime/OnnxRuntimeHelper.cc
            Runtime/OnnxRuntimeHelper.h
    )

    target_link_libraries(${CMAKE_PROJECT_NAME}
        PRIVATE
            QGC::OnnxRuntime
    )

    qgc_deploy_onnxruntime_runtime(${CMAKE_PROJECT_NAME})

    target_compile_definitions(${CMAKE_PROJECT_NAME}
        PRIVATE
            QGC_ENABLE_ONNXRUNTIME=1
    )
    if(QGC_ENABLE_NLU_ONNX)
        target_sources(${CMAKE_PROJECT_NAME}
            PRIVATE
                NLU/Gliner2IntentParser.cc
                NLU/Gliner2IntentParser.h
                NLU/Gliner2OnnxEngine.cc
                NLU/Gliner2OnnxEngine.h
        )
        target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE QGC_ENABLE_NLU_ONNX=1)
    endif()
    if(QGC_ENABLE_STT_ONNX)
        include(QGCSherpaOnnx)
        target_sources(${CMAKE_PROJECT_NAME}
            PRIVATE
                STT/OnnxSttEngine.cc
                STT/OnnxSttEngine.h
        )
        target_link_libraries(${CMAKE_PROJECT_NAME}
            PRIVATE
                QGC::SherpaOnnx
        )
        target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE QGC_ENABLE_STT_ONNX=1)
    endif()
    if(QGC_ENABLE_STT_VAD_ONNX)
        target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE QGC_ENABLE_STT_VAD_ONNX=1)
    endif()
endif()
