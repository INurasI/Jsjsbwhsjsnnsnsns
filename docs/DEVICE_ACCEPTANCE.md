# One-pass Android acceptance check

> **Legacy / not current acceptance:** The checklist below describes a prior PS2-only prototype and does not apply to the active Windows PC port. PS2 is out of scope. Current acceptance is limited to safe PC InstallShield header/index inspection; gameplay acceptance will be defined only after PC assets and formats are verified.

Use only the APK from the latest `android-preview-*` release; older previews are superseded. The game screen shows the app version/build number at top center so a single capture identifies the exact build.

1. Install and open the APK, tap **Играть: Training Grounds (кандидат первой карты)**, then choose the same PS2 ISO. This uses resource 1245 plus the inventory-derived Turtle GEO candidate (resource 35 / key `0x890008d1`); if the parser rejects either, the app shows the loader error and the advanced import still permits changing the indices.
2. In one short recording (or a few screenshots if recording is inconvenient), show the build stamp and scene, move/turn the player, try jump/dodge/look, and toggle the skeleton and EVE-candidate animation / next clip when enabled. Attack is not implemented yet; this check is for the first map's loading, geometry, movement and collision, not combat acceptance.
3. Include one view of the floor/environment from a different camera angle. This is the important check for large broken polygons and color appearance.
4. If a control says unavailable (for example CPU skin), leave it visible in the capture; do not spend time retrying it.

This is a smoke/visual acceptance pass, not a claim that game behavior or original materials are complete. Report the single observed pass/fail plus the capture; the stamp makes it actionable without another build-identification round.
