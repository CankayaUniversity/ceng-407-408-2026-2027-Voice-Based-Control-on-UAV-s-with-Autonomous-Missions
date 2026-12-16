# Local STT Evaluation, Audio Preprocessing, and Multi-Engine Benchmark Policy

## Context
Phase 1 validated the offline speech-to-text pipeline using `WhisperEngine` (`whisper.cpp` v1.9.5, `ADR-0009`) with greedy decoding and `DspNoiseFilter` (60/80/120 Hz Butterworth high-pass filter + amplitude noise gate). Practical testing revealed high error rates on `base` and `small` Whisper models for Turkish and UAV-domain code-switching (*arm et, disarm, RTL, waypoint, irtifa, swarm*), susceptibility to silence/noise hallucinations, and potential word-onset clipping from amplitude gating. To select an optimal Phase 2 local STT pipeline objectively—parallel to `ADR-0013` for Local NLU—we must evaluate audio preprocessing, decoding tuning, domain fine-tuning, and multiple native C++ STT backends reproducibly offline (`ADR-0004`, `ADR-0006`).

## Decision
1. **Decoupled NLU-Bypass Bilingual Audio Benchmark (`REQ-CORE-078`, `REQ-CORE-081`, `REQ-CORE-111`, Milestone #7 `2027-02-01` – `2027-05-15`)**:
   - Decouple the bilingual audio benchmark dataset (`#161`), standalone C++ `SttBenchmark` runner (`#162`), baseline Whisper evaluation (`#163`), comparative multi-engine evaluation (`#173`), and comparative report (`#174`) into the dedicated **Voice (STT & NLU) Datasets & Comparative Benchmarking** milestone (`#183`) so Phase 2 backend, preprocessing, and fine-tuning deliverables in Milestone #4 proceed without blocking on full-corpus dataset curation.
   - Maintain a version-controlled Turkish + English 16 kHz Mono PCM `.wav` + JSON manifest benchmark covering four categories: (a) clean commands, (b) UAV domain terminology & TR/EN code-switching, (c) noisy environments (wind, propeller, ambient noise at varying SNR), and (d) silence / non-speech hallucination traps.
   - Execute all engines headlessly via `SttBenchmark` bypassing NLU, reporting WER, CER, Domain-Term Accuracy, Non-Speech Hallucination Rate, RTF, Cold Load Time (ms), p50/p95 Latency (ms), and Peak RSS/VRAM (MB) to recommend default STT profiles for CPU/GPU hardware tiers while keeping all implemented engines selectable in Settings.
2. **Modular Audio Preprocessing & Neural VAD (`REQ-CORE-005`, `REQ-CORE-072`, `REQ-CORE-112`, Milestone #4)**:
   - Audit existing `DspNoiseFilter` A/B onset-clipping behavior, add RMS/peak audio normalization, integrate a lightweight local neural VAD (Silero VAD) with pre/post-speech padding for silence trimming and non-speech rejection prior to STT, and implement a neural denoiser (`RnNoiseFilter`) behind `NoiseFilterInterface`.
   - Every preprocessing stage must be toggleable, verified via unit/sample tests in Milestone #4, and A/B quantified on the full corpus in Milestone #7 (`#173`).
3. **Multi-Engine Native C++ STT Selection (`REQ-CORE-006`, `REQ-CORE-082`, `REQ-CORE-083`, `ADR-0009`, `ADR-0016`, Milestone #4)**:
   - Extend `SttEngineType` (`Whisper`, `Onnx`, `CTranslate2`, `Vosk`), `SttEngineFactory`, and `SttModelResolver` to auto-discover and run all implemented STT backends selectable from Voice Command Settings:
     - `WhisperEngine` (`whisper.cpp` GGML — baseline, tuned beam/no-speech decoding, and UAV-domain LoRA fine-tuned `q5_0`/`q8_0` models)
     - `FasterWhisperEngine` (`CTranslate2` C++ INT8/FP16 backend)
     - `OnnxSttEngine` (`onnxruntime` / Sherpa-ONNX C++ backend supporting lightweight multilingual ASR models such as Whisper ONNX, Moonshine, SenseVoice, Parakeet, or Zipformer)
4. **Disjoint Fine-Tuning Data Policy (`#171` -> `#161`)**:
   - Because Whisper LoRA fine-tuning (`#171`, `#172`) executes in Milestone #4 ahead of the Milestone #7 benchmark dataset (`#161`), `#171` must commit a deterministic utterance and speaker manifest for its training/validation corpus, and `#161` must enforce an automated zero-overlap leakage check against `#171` to prevent data leakage. Real transcription error samples observed during STT benchmarking (`#173`) may be fed downstream into `#83`'s `STT-noisy` NLU test category.

## Why
Grounding audio preprocessing, decoding tuning, domain fine-tuning, and multi-engine selection in identical offline C++ benchmark metrics removes guesswork, suppresses silence hallucinations, and preserves `ADR-0009`'s zero-config operator experience.
