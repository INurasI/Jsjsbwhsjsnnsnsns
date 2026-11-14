# audio — Stage 9 (sound.big/.fat)

**Status:** 5.2/9.0 — paired reader done (metadata-only, no decode).

`sound.big` = blob, `sound.fat` = index (16/24/32 entry heuristic, LE/BE detect). Probe reads hex head for validation (no WAV/OGG assumption). Ubisoft *_L# layered tracks need DecUbiSndGui — not yet decoded.

Future: AAudio/Oboe streaming, async like dekamaru zone-load fix.
