# One-pass Android acceptance check

Use only the APK from the latest `android-preview-*` release; older previews are superseded. The game screen shows the app version/build number at top center so a single capture identifies the exact build.

1. Install and open the APK, choose the same PS2 ISO, and load the original PS2 level.
2. In one short recording (or a few screenshots if recording is inconvenient), show the build stamp and scene, move/turn the player, try jump/attack/dodge/look, and toggle the skeleton and EVE-candidate animation / next clip when enabled.
3. Include one view of the floor/environment from a different camera angle. This is the important check for large broken polygons and color appearance.
4. If a control says unavailable (for example CPU skin), leave it visible in the capture; do not spend time retrying it.

This is a smoke/visual acceptance pass, not a claim that game behavior or original materials are complete. Report the single observed pass/fail plus the capture; the stamp makes it actionable without another build-identification round.
