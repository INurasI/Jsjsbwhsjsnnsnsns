# Native input — touch, keyboard, and gamepad

The gameplay prototype now has a visible native overlay and a single tested input path:

- Left virtual stick: movement, aspect-correct in portrait and landscape. The touch pointer stays captured by the stick until release.
- Right virtual stick: camera yaw/orbit input; movement is camera-relative.
- On-screen face controls: Attack, Jump, Dodge, Special, and Pause. Different fingers can hold different controls; releasing one pointer cannot clear another action.
- Android gamepads: left/right analog sticks, D-pad, A/B/X/Y, L1/R1, Start/Select.
- Keyboard fallback: WASD/arrows, Space/J/K/L, Escape.
- Pointer IDs are passed without modulo aliasing; Android's 0–31 ID range is supported. `ACTION_CANCEL` and activity pause clear held inputs.

The control layout is drawn in `MainActivity.NativeControlsOverlay`; normalized centers/radii are mirrored by `InputConfig` in `input.h`. The renderer/gameplay remains a synthetic prototype, not TMNT's original controls or content. Native input and gameplay behavior have host smoke tests; touch feel still needs verification on the user's phone.
