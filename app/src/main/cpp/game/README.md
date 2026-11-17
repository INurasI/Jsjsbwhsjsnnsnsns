# game — Stage 7, 8, 12 (scene, character, physics, gameplay, loop)

**Status:** native gameplay foundation. PS2 GAO/GEO scenes now supply a bounded, spatially indexed set of provisional walkable-surface triangles; this enables falling/jump/landing against decoded floor geometry. It is not the game's authored Jade collision system, and the campaign, scripted movement, combat, enemies, triggers, walls/ceilings, materials and textures are still absent.

## Modules

| File | Stage | Purpose |
|---|---|---|
| `scene.h/.cpp` | 7 | SceneDesc/SceneObject, createFromDesc, createSyntheticMenu (3 objects) |
| `character.h/.cpp` | 7 | Skeleton 7 bones, Turtle enum, loadSynthetic(Leo), tick loop |
| `camera.h/.cpp` | 7 | Camera FOV 59.37908, lookAt/update |
| `collision.h/.cpp` | 8 | CollisionWorld AABB/fallback ground plus spatially indexed triangle height queries |
| `ps2_scene_collision.h/.cpp` | 8 | Extracts near-horizontal walkable surfaces from decoded PS2 GEO placements, converts Z-up→Y-up, bounds the triangle budget |
| `physics.h/.cpp` | 8 | Physics gravity -19.6 / jump 6 / move 4, PhysicsState, tick with ground clamp |
| `save.h/.cpp` | 8 | SaveSystem checksum (FNV), save/load binary (levelId + pos + turtle + checksum) |
| `gameplay.h/.cpp` | 8 | Gameplay integrating Input+Physics+Character+Camera+Collision, camera-relative movement, edge-triggered actions and pause/resume |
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

## Runtime timing and controls

`FixedStepClock` keeps native gameplay at 60 Hz across variable render rates, limits catch-up to five simulation steps, and discards excess hitch time instead of applying a large unstable physics delta. `InputEdgeLatch` carries brief attack/jump/dodge/special/pause presses across render frames that did not advance simulation. Pause is a rising-edge toggle; `Gameplay::resetPlayer` clears pause/action state and places the player safely when an asset is replaced. Jump velocity comes from `PhysicsConfig`, and the level renderer rotates the Turtle toward its last movement direction (local forward is provisionally assumed to be +Z).

## Native preview movement axes

Left-stick horizontal movement follows screen directions, not raw world-axis signs: with camera yaw zero, pressing right moves along negative world X because the preview camera's visible right vector is `-X`; pressing left moves along positive world X. Forward movement is rotated with camera yaw. Regression coverage checks both lateral directions and camera-relative forward movement.

See `docs/ARCHITECTURE.md` §4.1 and `docs/TESTING.md` for test coverage.
