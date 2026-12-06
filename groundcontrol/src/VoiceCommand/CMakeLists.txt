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
        DeterministicMatcher.cc
        DeterministicMatcher.h
        IntentParserInterface.h
        MissionIntent.h
        SpeechToTextInterface.h
        SttEngineFactory.cc
        SttEngineFactory.h
        SttModelManager.cc
        SttModelManager.h
        SttModelResolver.cc
        SttModelResolver.h
        VehicleStateSnapshot.h
        VoiceCommandManager.cc
        VoiceCommandManager.h
        VoiceCommandQueueRunner.cc
        VoiceCommandQueueRunner.h
        VoiceCommandWorker.cc
        VoiceCommandWorker.h
        WhisperEngine.cc
        WhisperEngine.h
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

include(QGCWhisper)

target_link_libraries(${CMAKE_PROJECT_NAME}
    PRIVATE
        QGC::Whisper
)
