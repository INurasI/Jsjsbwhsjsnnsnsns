# audio — Stage 9 (sound.big/.fat)

**Status:** 9.0 — `AudioEngine` (Oboe on Android / host stub) + paired reader.

`AudioEngine` (`audio_engine.h/.cpp`) — state machine `init → load → play/stop → pause/resume → release`.
- Android build defines `TMNT_USE_OBOE` and links Oboe; opens one Float output stream.
- Host build stubs the stream so the state machine is testable (tests pass).
- PCM s16le only; `load` rejects sample-rate mismatch (resampler is a later stage).
- Ubisoft compressed tracks from `sound.big` still need DecUbiSndGui decode — not yet.

`SoundReader` (`sound_reader.h/.cpp`) — paired reader, metadata-only, no decode:
`sound.big` = blob, `sound.fat` = index (16/24/32 entry heuristic, LE/BE detect). Probe reads hex head for validation (no WAV/OGG assumption).
