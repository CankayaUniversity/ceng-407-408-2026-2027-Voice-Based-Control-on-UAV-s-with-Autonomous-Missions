# Local STT Evaluation, Audio Preprocessing, and Multi-Engine Benchmark Policy

## Context
Phase 1 validated the offline speech-to-text pipeline using `WhisperEngine` (`whisper.cpp` v1.9.5, `ADR-0009`) with greedy decoding and `DspNoiseFilter` (60/80/120 Hz Butterworth high-pass filter + amplitude noise gate). Practical testing revealed high error rates on `base` and `small` Whisper models for Turkish and UAV-domain code-switching (*arm et, disarm, RTL, waypoint, irtifa, swarm*), susceptibility to silence/noise hallucinations, and potential word-onset clipping from amplitude gating. To select an optimal Phase 2 local STT pipeline objectively—parallel to `ADR-0013` for Local NLU—we must evaluate audio preprocessing, decoding tuning, domain fine-tuning, and multiple native C++ STT backends reproducibly offline (`ADR-0004`, `ADR-0006`).

## Decision
1. **NLU-Bypass Bilingual Audio Benchmark (`REQ-CORE-078`, `REQ-CORE-081`, `REQ-CORE-111`)**:
   - Maintain a version-controlled Turkish + English 16 kHz Mono PCM `.wav` + JSON manifest benchmark covering four categories: (a) clean commands, (b) UAV domain terminology & TR/EN code-switching, (c) noisy environments (wind, propeller, ambient noise at varying SNR), and (d) silence / non-speech hallucination traps.
   - Execute all engines headlessly via a standalone C++ `SttBenchmark` runner bypassing NLU, reporting WER, CER, Domain-Term Accuracy, Non-Speech Hallucination Rate, RTF, p50/p95 Latency (ms), and Peak RSS/VRAM (MB).
2. **Modular Audio Preprocessing & Neural VAD (`REQ-CORE-005`, `REQ-CORE-072`, `REQ-CORE-112`)**:
   - Audit existing `DspNoiseFilter` A/B impact on WER, add RMS/peak audio normalization, integrate a lightweight local neural VAD (Silero VAD) with pre/post-speech padding for silence trimming and non-speech rejection prior to STT, and evaluate a neural denoiser (`RnNoiseFilter`) behind `NoiseFilterInterface`.
   - Every preprocessing stage must be toggleable and justified by measured A/B improvements on WER or hallucination rate.
3. **Multi-Engine Native C++ STT Evaluation (`REQ-CORE-006`, `REQ-CORE-082`, `REQ-CORE-083`, `ADR-0009`, `ADR-0016`)**:
   - Extend `SttEngineType` (`Whisper`, `Onnx`, `CTranslate2`, `Vosk`), `SttEngineFactory`, and `SttModelResolver` to auto-discover and run:
     - `WhisperEngine` (`whisper.cpp` GGML — baseline, tuned beam/no-speech decoding, and UAV-domain LoRA fine-tuned `q5_0`/`q8_0` models)
     - `FasterWhisperEngine` (`CTranslate2` C++ INT8/FP16 backend)
     - `OnnxSttEngine` (`onnxruntime` / Sherpa-ONNX C++ backend supporting lightweight multilingual ASR models such as Whisper ONNX, Moonshine, SenseVoice, Parakeet, or Zipformer)
4. **Disjoint Fine-Tuning Data Policy**:
   - Any synthetic or recorded TR/EN UAV training corpus used for Whisper LoRA fine-tuning must be strictly disjoint from the benchmark test set to prevent data leakage. Real transcription error samples observed during STT benchmarking may be fed downstream into Epic `#76`'s `STT-noisy` NLU test category (`#83`).

## Why
Grounding audio preprocessing, decoding tuning, domain fine-tuning, and multi-engine selection in identical offline C++ benchmark metrics removes guesswork, suppresses silence hallucinations, and preserves `ADR-0009`'s zero-config operator experience.
