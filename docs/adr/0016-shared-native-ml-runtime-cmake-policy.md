# Shared Native ML Runtime CMake Policy Across STT and NLU

## Context
Both the Local NLU Evaluation Epic (`#76`, `ADR-0013`) and the parallel Local STT Evaluation, Audio Preprocessing & Model Optimization Epic (Milestone #4, `ADR-0017`) integrate native C++ machine learning runtimes (`onnxruntime`, `CTranslate2`, and `ggml`/Vulkan via `whisper.cpp` and `llama.cpp`) directly in-process within QGroundControl (`ADR-0006`). Without a shared CMake policy, parallel development across the two epics risks duplicate third-party fetches, incompatible compiler/linker flags, or `ggml` / `ggml-vulkan` duplicate symbol conflicts, while needlessly coupling or blocking independent workstreams.

## Decision
1. **Single Shared Runtime Target per Library**:
   - Maintain one canonical CMake discovery/integration module per ML runtime (`onnxruntime`, `CTranslate2`, and shared `ggml` + `ggml-vulkan`) within QGC's CMake build tree so STT and NLU subsystems link against the exact same imported or built targets (`QGC::OnnxRuntime`, `QGC::CTranslate2`, and shared `ggml` targets).
2. **Composable Opt-In Feature Flags**:
   - Keep subsystem backend CMake options (`QGC_ENABLE_NLU_ONNX`, `QGC_ENABLE_STT_ONNX`, `QGC_ENABLE_STT_VAD_ONNX`; `QGC_ENABLE_NLU_CT2`, `QGC_ENABLE_STT_CT2`; `QGC_ENABLE_NLU_LLAMA`) opt-in (`OFF` by default) so standard QGC builds remain fast and free of extra ML dependencies.
   - Enabling any subsystem flag internally activates the corresponding shared runtime option (`QGC_ENABLE_ONNXRUNTIME`, `QGC_ENABLE_CTRANSLATE2`, or shared `ggml`), preventing duplicate `FetchContent` or `find_package` invocations when both STT and NLU flags are enabled together.
3. **Non-Blocking Cross-Epic Coordination**:
   - Whichever epic lands a runtime's CMake integration first provides the shared helper module (`#87` for ONNX Runtime, `#187` for CTranslate2, `#89` for `ggml`/Vulkan deduplication); the parallel epic reuses those shared targets without redefining them.
   - Cross-epic GitHub issues use non-blocking `Relates to` references rather than hard blocking dependencies.
4. **Cross-Platform & GPU Fallback Parity**:
   - Each shared runtime integration must support Linux and Windows, default to CPU execution, allow optional GPU/Vulkan acceleration with automatic CPU fallback (`REQ-CORE-089`, `REQ-CORE-090`, `REQ-CORE-102`), and suppress third-party compiler warnings via `qgc_disable_dependency_warnings`.

## Why
Centralizing ML runtime CMake targets prevents duplicate fetches, binary bloat, and `ggml`/Vulkan linker symbol collisions while allowing the Phase 2 Local STT and Local NLU epics to proceed independently in parallel under Milestone #4.
