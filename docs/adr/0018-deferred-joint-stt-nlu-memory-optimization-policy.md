# Deferred Joint STT and NLU Memory (RAM/VRAM) and Co-Residency Optimization Policy

## Context
During Phase 2 (Milestone #4), the Local STT Multi-Engine Epic (`#156`, `ADR-0017`) and the Local NLU Multi-Backend Epic (`#76`, `ADR-0013`) run in parallel to deliver all runtime-selectable native C++ STT and NLU engines behind Voice Command Settings (`ADR-0009`, `REQ-CORE-113`), while empirical corpus benchmarking is decoupled into the dedicated **Voice (STT & NLU) Datasets & Comparative Benchmarking** milestone (`#183`, `2027-02-01` – `2027-05-15`). In live QGroundControl operation, STT (`SttService` / `SttWorker` on `SttWorkerThread`) and NLU (`NluService` / `NluWorker` on `NluWorkerThread`) run on stage-isolated worker threads (`#185`), execute inference sequentially through `VoiceCommandManager`, pre-warm sequentially on Push-to-Talk press (STT first, then NLU per `REQ-CORE-086`, `REQ-CORE-102`) to bound concurrent load spikes, and share host RAM, GPU VRAM (Vulkan/CUDA), and CPU threads alongside QGC video decoding and telemetry (`ADR-0008`). Optimizing joint cross-stage memory budgets prematurely—before empirical baselines are gathered across the settings-selectable STT and NLU models—would add unnecessary complexity and tightly couple two parallel implementation epics.

## Decision
1. **Explicit Deferral Until Benchmarking Deliverables Complete**:
   - Joint STT + NLU RAM/VRAM budgeting, co-residency policy, and cross-stage eviction/offload optimization are formally deferred until the dedicated Voice Dataset & Comparative Benchmarking deliverables (`#183`: `#104` and `#174`) complete and produce empirical telemetry across the settings-selectable STT and NLU engines.
2. **Mandatory Measurement Inputs from Both Benchmark Suites**:
   - Both benchmark suites (`IntentParserBenchmark` in `#86` and `SttBenchmark` in `#162`) must record per-model CPU and GPU Peak RSS (MB), VRAM footprint (MB), cold model load time (ms), and warm p50/p95 inference latency (ms) across all runtime-selectable engines so the joint optimization phase begins with exact empirical baselines.
3. **Planned Post-Evaluation Scope**:
   - Once empirical baselines and recommended default settings profiles are published (`#104`, `#174`), define and implement:
     - A combined end-to-end latency budget (PTT release to operator confirmation dialog) and combined RAM/VRAM ceiling.
     - Coordinated GPU vs. CPU placement (e.g., pinning the heavier model to Vulkan GPU and the lighter model to CPU, or mixed quantization) under constrained VRAM.
     - Coordinated `SttService` / `NluService` lifecycle management tuning pre-warm ordering, shared idle-unload budgets (`REQ-CORE-087`, `REQ-CORE-088`, `REQ-CORE-102`), and low-memory fallback behavior.

## Why
Decoupling Phase 2 multi-backend implementation (`#76`, `#156`) and post-implementation benchmarking (`#183`) from speculative cross-model memory engineering lets teams ship settings-selectable engines cleanly while capturing the exact empirical telemetry needed to optimize co-residency across recommended profiles.
