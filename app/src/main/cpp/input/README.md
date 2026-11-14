# input — Stage 8/10 (touch + gamepad)

**Status:** 10.0+ — virtual joystick (left move, right camera), attack/jump/dodge/special/pause, deadZone (0.05 < radius 0.12), normalized coords, gamepad buttons + sticks.

Wired end-to-end:
- `InputManager` — pure logic, host-tested (stick drag in/out, button zones, gamepad buttons + sticks with deadzone).
- `onGamepadStick(left, x, y)` — left stick → move, right stick → camera, deadzone applied via `axisDeadZone`.
- `tmnt_jni.cpp` — `nativeInputSetScreen` / `nativeInputTouchDown/Move/Up` / `nativeInputGamepadButton` / `nativeInputGamepadStick` / `nativeInputTick`.
- `MainActivity.kt` — full-screen touch dispatcher: normalizes to 0..1, claims pointers on control zones (left stick `nx<0.6 && ny>0.55`, right buttons `nx>0.45 && ny>0.75`), passes taps through to folder-pick.

Next: draw the actual stick/button overlay, gamepad axis mapping, Stage 11 perf.
