/* Entry point for a Linux arm64 build of a recompiled Win32 game, on top of Recomp-Framework's win32 runtime.
 * It supplies what the Darwin app supplies (game settings, the entry into the runtime) without AppKit: the guest
 * runs on the process's main thread. Only the settings below are game-specific; the image is found at run time. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "rt32.h"

RtGame32 rt_game = {
    .name = "Teenage Mutant Ninja Turtles (2007) recompilation",
    .exe = "TMNTGame.exe",
    .win_dir = "C:\\Games\\TMNT",
    .docs_dir = "C:\\Users\\Player\\Documents",
    .image = "TMNTGame.exe",
    .steam_app_id = 0,
};

void rt_init(const char *image_path);
void rt_run(void);

void rt_cocoa_run(void (*fn)(void)) { fn(); }   // no AppKit on Linux: the guest runs on this thread

int rt_game_main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    rt_init(NULL);
    rt_run();
    return 0;
}

int main(int argc, char **argv) { return rt_game_main(argc, argv); }
