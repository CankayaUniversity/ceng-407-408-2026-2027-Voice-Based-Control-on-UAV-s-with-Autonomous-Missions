# Whisper decoding defaults (issue #167)

`WhisperEngine` uses whisper.cpp v1.9.5 with greedy sampling
(`best_of=1`, temperature 0), the configured language, and up to the
configured number of CPU threads. For PTT
utterances, `no_context=true`, `no_timestamps=false`, and `single_segment=false`
allow timestamp-delimited segments to be rejected independently. Timestamps
are not shown in the returned transcript. The upstream defaults for
`no_speech_thold=0.6` and `entropy_thold=2.4` are pinned explicitly;
`temperature_inc=0` disables stochastic retry/fallback on ambiguous audio.
The entropy threshold mostly matters for sequences longer than 32 tokens in
whisper.cpp, and without temperature fallback has little effect on short
commands. Beam search with beam size 3 was evaluated but is **not** the default:
it added latency on the available small-model samples without improving their
transcriptions.

After decoding, each segment with `no_speech_prob > 0.6` is dropped regardless
of the decoder's average log probability. This is stronger than whisper.cpp's
internal no-speech rule, which requires *both* high no-speech probability and
low log probability. A zero-valued PCM buffer is rejected before inference
(digital silence, no false positives on nonzero PCM). English (`en`) and
Turkish (`tr`) phrases from the pinned
[Whisper Hallucinations on Noise](https://huggingface.co/datasets/sachaarbonel/whisper-hallucinations)
dataset are embedded in `WhisperHallucinationsData.h` at compile time (only
11 vetted English and 6 vetted Turkish phrases, with their source counts;
the source CSV has 348 English and 24 Turkish entries). **The dataset is not a
blocklist:** it contains plausible real speech, including `you`, `the`, and
`abone ol`. Only the explicitly vetted video-outro/caption phrases are
embedded and rejected, for the configured language only. Comparison is
case-insensitive (including Turkish dotted/dotless I), ignores punctuation
and combining marks and repeated spacing, and matches complete segments
rather than substrings in commands. Segments with no letters or digits are
discarded. Other languages, including `auto`, do not use the list. Only
retained segments contribute to the transcript and mean text-token-probability
confidence (Whisper timestamp/special tokens are excluded). If none remain,
STT returns a failed result (no command). These media-specific phrases could
still be genuine speech; this conservative
policy is not a speech/noise classifier and should be checked against
recordings from the target microphones.

The snapshot comes from `phrases.csv` at revision
`05c3a97e8906426979fb7c4f64004af44104810c`
(SHA-256 `99c2896f655c8d05601fdbd363d58381dc8fa21e2e97891fa38a593c10b036eb`).
The dataset is by Sacha Arbonel (2025), licensed MIT; its notice is in
`WhisperHallucinations.LICENSE.txt`. To refresh the header deliberately,
download that **pinned** CSV and run
`python3 tools/generators/whisper_hallucinations.py --csv <path>`. The script
checks its hash, languages and vetted entries; neither building nor running
QGC downloads the dataset. The source observations used OpenAI Whisper on
noise-only clips, not whisper.cpp or real microphone speech, so counts do
not indicate the probability that an utterance is false. The stronger
probability gate can also reject speech under noise, favoring fewer false
commands over recall. These rules cannot establish that *all* quiet/noisy
audio is safe:
some models give silence a low `no_speech_prob`; planned VAD/non-speech
rejection work (#165) and the command-confirmation path remain important.

## Small local A/B check

Single warm in-process inference per setting, CPU only (4 threads), no GPU,
16 kHz mono audio, whisper.cpp v1.9.5. **These are illustrative spot checks,
not a WER or statistically reliable latency benchmark.** Measured durations
exclude model loading. Input: 2 s digital silence; English `espeak-ng` audio
for "Arm the drone then return to launch"; whisper.cpp's bundled 11 s `jfk.wav`
as unrelated speech. `baseline` = greedy, single segment, no timestamps;
`split` = greedy, timestamp-delimited segments; `beam` = split + beam size 3;
`hints` = split + opt-in initial prompt
`arm, disarm, RTL, waypoint, irtifa, swarm`.
All settings use temperature increment 0 and no-speech threshold 0.6.

| Model | Clip | Baseline | Split | Beam | Hints |
| --- | --- | ---: | ---: | ---: | ---: |
| tiny | silence | 580 ms | 610 ms | 650 ms | 718 ms |
| tiny | arm/RTL | 653 ms | 573 ms | 588 ms | 598 ms |
| tiny | JFK | 815 ms | 816 ms | 895 ms | 793 ms |
| small | silence | 3309 ms | 3290 ms | 3606 ms | 3756 ms |
| small | arm/RTL | 3706 ms | 3871 ms | 4077 ms | 4021 ms |
| small | JFK | 4257 ms | 4053 ms | 4272 ms | 4105 ms |

In a separate pass, increasing `temperature_inc` to 0.2 or
`entropy_thold` to 3.0 with split/greedy decoding did not recover a better
command on either model; silence still transcribed as `you` (once with a
period). Cross-pass timings are not comparable to the table above.

These timings and raw outputs were captured at the whisper.cpp API boundary,
before `WhisperEngine`'s zero-PCM and segment filters. On both models,
baseline/split/beam transcribed the synthetic command as
`arm the drone and return to launch.` (the voice said "then"). With hints,
tiny instead omitted `arm`, and small produced
`arm, drone, and return to launch.` The JFK transcription was unchanged apart
from casing/punctuation. All silence settings returned `you` with reported
`no_speech_prob` below 0.001, so this particular false transcript is **not**
removed by the probability/phrase filter; `WhisperEngine` rejects the
digital-silence input before decoding instead. Changing the probability
threshold cannot fix this case. Keep `SttConfig::vocabularyHints` empty by
default; callers can opt in for a domain-specific model/recording only after
confirming it helps without degrading unrelated speech.

Recordings from real microphones, Turkish speech, noise, larger models, GPU
latency, repeated trials, and full-corpus WER/hallucination rates are **not**
covered here. Formal comparative benchmarking is tracked in #173.
