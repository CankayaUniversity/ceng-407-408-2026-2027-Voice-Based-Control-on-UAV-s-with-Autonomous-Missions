# Deferred Joint STT and NLU Memory (RAM/VRAM) and Co-Residency Optimization Policy

## Context
During Phase 2 (Milestone #4), the Local STT Evaluation & Optimization Epic (`ADR-0017`) and the Local NLU Evaluation Epic (`#76`, `ADR-0013`) run in parallel so each subsystem can independently measure accuracy, latency, and peak memory across candidate native C++ engines. In live QGroundControl operation, however, STT and NLU execute sequentially on `VoiceCommandWorker` (`#84`), pre-warm in parallel on Push-to-Talk press (`REQ-CORE-086`, `REQ-CORE-102`), and share host RAM, GPU VRAM (Vulkan/CUDA), and CPU threads alongside QGC video decoding and telemetry (`ADR-0008`). Optimizing joint memory budgets prematurely—before knowing which STT and NLU architectures win their Phase 2 evaluations—would add unnecessary complexity and tightly couple two parallel epics.

## Decision
1. **Explicit Deferral Until Both Phase 2 Evaluations Complete**:
   - Joint STT + NLU RAM/VRAM budgeting, co-residency policy, and cross-stage eviction/offload optimization are formally deferred to a dedicated post-evaluation phase immediately following completion of both Epic `#76` (`#104`) and the parallel Local STT Epic.
2. **Mandatory Measurement Inputs from Both Epics**:
   - Both benchmark suites (`IntentParserBenchmark` in `#86` and `SttBenchmark` in `ADR-0017`) must record per-model CPU and GPU Peak RSS (MB), VRAM footprint (MB), cold model load time (ms), and warm p50/p95 inference latency (ms) so the joint optimization phase begins with exact empirical baselines.
3. **Planned Post-Evaluation Scope**:
   - Once the winning Phase 2 STT and NLU production models are selected, define and implement:
     - A combined end-to-end latency budget (PTT release to operator confirmation dialog) and combined RAM/VRAM ceiling.
     - Coordinated GPU vs. CPU placement (e.g., pinning the heavier model to Vulkan GPU and the lighter model to CPU, or mixed quantization) under constrained VRAM.
     - Unified `VoiceCommandWorker` lifecycle management coordinating pre-warm ordering, shared idle-unload timers (`REQ-CORE-087`, `REQ-CORE-088`, `REQ-CORE-102`), and low-memory fallback behavior.

## Why
Decoupling Phase 2 STT and NLU experimentation avoids speculative cross-model memory engineering while ensuring both epics capture the exact empirical telemetry needed to optimize co-residency cleanly after production models are chosen.
