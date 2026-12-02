/* Platform layer stubs for the Linux arm64 build. The Darwin build's window, cursor, keyboard, mouse and gamepad
 * backend is in the framework's cocoa32.m and needs AppKit; the Android port replaces these functions. Until then
 * every stub reports once, on stderr, that the platform function is not implemented, and returns a value that
 * makes the game see no window and no gamepad. Nothing here reads or writes game data. */
#include <stdint.h>
#include <stdio.h>

static void unimplemented(const char *name) {
    static const char *seen[32];
    static int count;
    for (int i = 0; i < count; i++) if (seen[i] == name) return;
    if (count < 32) seen[count++] = name;
    fprintf(stderr, "[platform] %s: not implemented in this build\n", name);
}

uint8_t rt_keys[256];
int rt_mouse_x, rt_mouse_y, rt_mouse_dx, rt_mouse_dy, rt_mouse_dz;

void *rt_cocoa_create_window(uint32_t hwnd, const char *title, int w, int h) {
    (void)hwnd; (void)title; (void)w; (void)h;
    unimplemented("rt_cocoa_create_window");
    return NULL;
}
void rt_cocoa_set_size(uint32_t hwnd, int w, int h) { (void)hwnd; (void)w; (void)h; unimplemented("rt_cocoa_set_size"); }
void rt_cocoa_screen_size(int *w, int *h) { *w = 640; *h = 480; unimplemented("rt_cocoa_screen_size"); }
void rt_cocoa_set_cursor_null(int null) { (void)null; unimplemented("rt_cocoa_set_cursor_null"); }
int rt_cocoa_show_cursor(int show) { (void)show; unimplemented("rt_cocoa_show_cursor"); return 1; }
void rt_auto_event(const char *what) { (void)what; }
int gamepad_state(int user, uint8_t out[16], int guide) { (void)user; (void)out; (void)guide; unimplemented("gamepad_state"); return 0; }
int gamepad_connected(int user) { (void)user; unimplemented("gamepad_connected"); return 0; }
int gamepad_rumble(int user, uint16_t left, uint16_t right) { (void)user; (void)left; (void)right; unimplemented("gamepad_rumble"); return 0; }
