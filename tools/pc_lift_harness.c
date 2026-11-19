/*
 * pc_lift_harness.c — first-execution check for lifted PC TMNT code (research tool).
 *
 * This does NOT run the Windows game. It maps the statically reconstructed image into
 * guest memory as data, then calls a few individual *lifted* functions — the host C the
 * pcrecomp lifter produced for this project — through the generated dispatch table, and
 * compares what they return against what the original x86 instructions say. It is a
 * smoke test of the translation and of the host spine, not an Android build, not a game
 * run, and not a port percentage.
 *
 * Selected lifted bodies and the guest code they came from (all reachable in the walked
 * set; nothing here calls another function, so no Windows API is needed):
 *
 *   0x00412880  mov eax, [0x824588]              ; ret
 *   0x00428510  mov eax, [0x141a710]             ; ret
 *   0x006EAE40  mov eax, [esp+8]                  ; ret          (cdecl, second stack arg)
 *   0x006FF980  mov eax, [esp+4]; mov eax, [eax+0x24] ; ret      (pointer arg + field load)
 *   0x006FF9A0  mov eax, [esp+4]; mov eax, [eax+0xC]  ; ret      (pointer arg + field load)
 *
 * Build (compile everything the same way; do NOT pass -DRECOMP_MEM_BASE when the spine
 * was built without it, otherwise the harness and the lifted code disagree about where
 * guest memory lives):
 *
 *   FLAGS="-O1 -std=gnu11 -DRECOMP_GENERATED_CODE \
 *          -I<pcrecomp>/runtime/recomp32 -I<pcrecomp>/runtime/win32hle"
 *   gcc $FLAGS -c <pcrecomp>/runtime/win32hle/pe_loader.c -o pe_loader.o
 *   gcc $FLAGS -c tools/pc_lift_harness.c -o harness.o
 *   gcc $FLAGS harness.o pe_loader.o <spine partial .o> -lpthread -lm -o harness
 *
 * Run:  ./harness <reconstructed-image.exe>
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "win32hle.h"
#include "pe_loader.h"
#include "recomp_types.h"

/* The reconstruction's executable section, used only to cross-check the mapping against
 * raw file bytes: rr01 at VA 0x401000, file offset 0x6ee000. */
#define SEC_VA 0x00401000u
#define SEC_RAW 0x006ee000u

#define GETTER_A     0x00412880u
#define GETTER_A_VA  0x00824588u
#define GETTER_B     0x00428510u
#define GETTER_B_VA  0x0141A710u
#define STACK_ARG1   0x006EAE40u
#define FIELD_24     0x006FF980u
#define FIELD_0C     0x006FF9A0u

static int fails;

static void check(const char *what, int cond) {
    printf("%-64s %s\n", what, cond ? "PASS" : "FAIL");
    if (!cond) fails++;
}

static uint8_t *file_image;
static size_t file_len;

static uint32_t file_u32_at(uint32_t va) {
    long pos = (long)SEC_RAW + (long)(va - SEC_VA);
    if (!file_image || pos < 0 || (size_t)pos + 4 > file_len) return 0;
    uint32_t v;
    memcpy(&v, file_image + pos, 4);
    return v;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s <reconstructed-image.exe>\n", argv[0]); return 2; }
    const char *path = argv[1];

    FILE *f = fopen(path, "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        file_len = (size_t)ftell(f);
        fseek(f, 0, SEEK_SET);
        file_image = malloc(file_len);
        if (fread(file_image, 1, file_len, f) != file_len) { free(file_image); file_image = NULL; }
        fclose(f);
    }

    hle_mem_init();
    pe_image img;
    if (recomp_pe_map(path, &img) != 0) { fprintf(stderr, "harness: could not map %s\n", path); return 3; }
    printf("mapped image: base 0x%08X span 0x%X entry 0x%08X timestamp 0x%08X\n",
           img.base, img.span, img.entry, img.stamp);
    printf("dispatch table: %u lifted entries\n", recomp_dispatch_count);

    uint32_t unsorted = 0;
    for (uint32_t i = 1; i < recomp_dispatch_count; i++)
        if (recomp_dispatch_table[i].address <= recomp_dispatch_table[i - 1].address) unsorted++;
    check("dispatch table is sorted the way recomp_lookup requires", unsorted == 0);

    /* 1. mapping: guest memory must show the file's bytes, at code bytes that are
     *    definitely non-zero (the entry function's own prologue). */
    int code_match = file_image != NULL &&
        memcmp(hle_ptr(GETTER_A), file_image + ((ptrdiff_t)SEC_RAW + (GETTER_A - SEC_VA)), 16) == 0;
    check("mapping: 16 guest code bytes equal the raw section bytes", code_match);
    check("mapping: guest word at probe A matches the raw section", MEM32(GETTER_A_VA) == file_u32_at(GETTER_A_VA));
    check("mapping: guest word at probe B matches the raw section", MEM32(GETTER_B_VA) == file_u32_at(GETTER_B_VA));

    /* 2/3. lifted absolute getters: return the mapped word, re-read it after a write */
    check("lookup finds every lifted function under test",
          recomp_lookup(GETTER_A) && recomp_lookup(GETTER_B) &&
          recomp_lookup(STACK_ARG1) && recomp_lookup(FIELD_24) && recomp_lookup(FIELD_0C));

    uint32_t a_file = file_u32_at(GETTER_A_VA);
    uint32_t b_file = file_u32_at(GETTER_B_VA);
    printf("lifted getters: eax 0x%08X and 0x%08X\n",
           hle_call_guest(GETTER_A, 0, NULL), hle_call_guest(GETTER_B, 0, NULL));
    check("lifted `mov eax,[abs]; ret` returns the mapped word (A)",
          hle_call_guest(GETTER_A, 0, NULL) == a_file);
    check("lifted `mov eax,[abs]; ret` returns the mapped word (B)",
          hle_call_guest(GETTER_B, 0, NULL) == b_file);

    const uint32_t sentinel = 0xC0FFEE11u;
    MEM32(GETTER_A_VA) = sentinel;
    check("lifted getter re-reads guest memory after a host write",
          hle_call_guest(GETTER_A, 0, NULL) == sentinel);
    MEM32(GETTER_A_VA) = a_file;
    check("lifted getter returns the original word again after restore",
          hle_call_guest(GETTER_A, 0, NULL) == a_file);

    /* 4. argument passing: `mov eax, [esp+8]; ret` returns the second stack argument */
    uint32_t args2[2] = { 0x11111111u, 0x22222222u };
    check("lifted `mov eax,[esp+8]; ret` returns the second stack argument",
          hle_call_guest(STACK_ARG1, 2, args2) == args2[1]);
    args2[1] = 0x33334444u;
    check("same lifted call reflects a changed argument",
          hle_call_guest(STACK_ARG1, 2, args2) == args2[1]);

    /* 5. pointer argument + field loads: guest heap block through hle_alloc */
    uint32_t buf_va = hle_va(hle_alloc(64));
    check("guest heap block allocated for the pointer-argument test", buf_va != 0);
    memset(hle_ptr(buf_va), 0, 64);
    MEM32(buf_va + 0x24) = 0xA5A50024u;
    MEM32(buf_va + 0x0C) = 0x5A5A000Cu;
    uint32_t one[1] = { buf_va };
    check("lifted `mov eax,[esp+4]; mov eax,[eax+0x24]; ret` reads the field",
          hle_call_guest(FIELD_24, 1, one) == 0xA5A50024u);
    check("lifted `mov eax,[esp+4]; mov eax,[eax+0xC]; ret` reads the field",
          hle_call_guest(FIELD_0C, 1, one) == 0x5A5A000Cu);

    /* 6. stability: 500 calls, changing the field each time, no wrong result or crash */
    int drift = 0;
    for (int i = 0; i < 500; i++) {
        uint32_t v = 0x1000u + (uint32_t)i;
        MEM32(buf_va + 0x24) = v;
        if (hle_call_guest(FIELD_24, 1, one) != v) drift++;
    }
    check("500 lifted calls through a guest pointer: every result correct", drift == 0);

    printf("\n%s\n", fails ? "HARNESS: failures (see above)" : "HARNESS: all checks passed");
    printf("Scope: a few translated instructions, one host, no Android, no game run.\n");
    return fails != 0;
}
