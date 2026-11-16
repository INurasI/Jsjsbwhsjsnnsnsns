# game — Stage 7, 8, 12 (scene, character, physics, gameplay, loop)

**Status:** foundation modules only. Host control tests pass, but these modules do not yet load the original game's assets or implement its campaign/gameplay.

## Modules

| File | Stage | Purpose |
|---|---|---|
| `scene.h/.cpp` | 7 | SceneDesc/SceneObject, createFromDesc, createSyntheticMenu (3 objects) |
| `character.h/.cpp` | 7 | Skeleton 7 bones, Turtle enum, loadSynthetic(Leo), tick loop |
| `camera.h/.cpp` | 7 | Camera FOV 59.37908, lookAt/update |
| `collision.h/.cpp` | 8 | CollisionWorld AABB + ground check, setGround/check/isOnGround |
| `physics.h/.cpp` | 8 | Physics gravity -19.6 / jump 6 / move 4, PhysicsState, tick with ground clamp |
| `save.h/.cpp` | 8 | SaveSystem checksum (FNV), save/load binary (levelId + pos + turtle + checksum) |
| `gameplay.h/.cpp` | 8 | Gameplay integrating Input+Physics+Character+Camera+Collision, tick input→vel→jump→camera |
| `game_loop.h/.cpp` | 12 | GameLoop: input → gameplay → renderer → perf → auto-save → audio |

## GameLoop features

- **Auto-save**: `savePath`, `saveIntervalFrames`, `saveLevelId` in config; periodic save in `step()`.
- **Force save**: `saveNow()` — immediate save with position + turtle.
- **Load save**: `loadSave(path)` — restores pos + vel + onGround + turtle.
- **Audio integration**: `setAudio(audio, jumpSoundId, attackSoundId)` — edge-triggered sounds.
- **Diagnostics**: `totalSaves()`, `lastSaveError()`, `perf()`.

## JNI entry points (from tmnt_jni.cpp)

`nativeLoopInit`, `nativeLoopStep`, `nativeLoopPerfReport`,
`nativeLoopSetSavePath`, `nativeLoopSetAudio`, `nativeLoopLoadSave`.

## Native preview movement axes

Left-stick horizontal movement follows screen directions, not raw world-axis signs: with camera yaw zero, pressing right moves along negative world X because the preview camera's visible right vector is `-X`; pressing left moves along positive world X. Forward movement is rotated with camera yaw. Regression coverage checks both lateral directions and camera-relative forward movement.

See `docs/ARCHITECTURE.md` §4.1 and `docs/TESTING.md` for test coverage.
