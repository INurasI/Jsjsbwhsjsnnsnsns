# game — Stage 7, 8, 12 (scene, character, physics, gameplay, loop)

**Status:** native gameplay foundation. PS2 GAO/GEO scenes and decoded PC static geometry each supply a bounded, spatially indexed set of provisional walkable-surface triangles (`ps2_scene_collision` and `pc_scene_collision` are parallel modules with different inputs, not one built on the other); this enables falling/jump/landing against decoded floor geometry. It is not the game's authored Jade collision system, and the campaign, scripted movement, combat, enemies, triggers, walls/ceilings, materials and textures are still absent.

## Modules

| File | Stage | Purpose |
|---|---|---|
| `scene.h/.cpp` | 7 | SceneDesc/SceneObject, createFromDesc, createSyntheticMenu (3 objects) |
| `character.h/.cpp` | 7 | Skeleton 7 bones, Turtle enum, loadSynthetic(Leo), tick loop |
| `camera.h/.cpp` | 7 | Camera FOV 59.37908, lookAt/update |
| `collision.h/.cpp` | 8 | CollisionWorld AABB/fallback ground plus spatially indexed triangle height queries |
| `ps2_scene_collision.h/.cpp` | 8 | Extracts near-horizontal walkable surfaces from decoded PS2 GEO placements, converts Z-up→Y-up, bounds the triangle budget |
| `pc_scene_collision.h/.cpp` | 8 | The same extraction for decoded PC static geometry: measured up axis, absolute slope test, area-weighted spawn cell, and the source→native matrix the renderer must reuse |
| `player_proxy.h/.cpp` | 8 | Closed outward-wound box in the decoded-mesh vertex layout, used as the player body until a PC character rig exists; base at the floor, not at the body centre |
| `physics.h/.cpp` | 8 | Physics gravity -19.6 / jump 6 / move 4, PhysicsState, tick with ground clamp |
| `save.h/.cpp` | 8 | SaveSystem checksum (FNV), save/load binary (levelId + pos + turtle + checksum) |
| `gameplay.h/.cpp` | 8 | Gameplay integrating Input+Physics+Character+Camera+Collision, camera-relative movement, edge-triggered actions and pause/resume |
| `game_loop.h/.cpp` | 12 | GameLoop: input → gameplay → renderer → perf → auto-save → audio |

## PC walk mode

`nativeLoadPcBig42SceneWalkable` is the only entry here that gives the player a floor on PC assets. It
differs from the PS2 path in two ways that come from the data rather than from preference: the PC geometry
stream carries one winding per face, so faces are accepted on |normal·up| with the up axis *measured*
(`assessPcUpAxis`, area-weighted, ambiguity reported) instead of being fixed at Z-up; and the spawn point
is chosen by floor area per cell, because the PC readers expose no STARTPOINT transform for the app to
trust. The extractor returns the source→native matrix it used and the renderer applies that, so the visible
level and the walkable level cannot drift apart. `player_proxy` supplies a body; there is no PC character
rig. Both modules are host-tested (`tests/test_pc_scene_collision.cpp`, `tests/test_player_proxy.cpp`).
Nothing in this section has been run on a device or against a decoded level.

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
