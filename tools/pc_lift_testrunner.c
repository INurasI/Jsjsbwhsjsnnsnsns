/*
 * pc_lift_testrunner.c — drive lifted functions with an explicit guest state and dump results.
 *
 * Companion to tools/pc_lift_emu_diff.py. Each line of the input CSV is
 *
 *   func_va,test_index,nargs,a0..aN,eax,ecx,edx,esp,ebx,ebp,esi,edi,nseed,(addr,val)*nseed,ndump,addr*ndump
 *
 * (hex/decimal accepted). Semantics chosen so a lifted run and an emulated run of the guest's
 * own bytes see the *same* machine:
 *
 *   - registers are written into the runtime register file;
 *   - `esp` is the entry ESP, i.e. [esp] is the return address and [esp+4*(i+1)] the i-th
 *     argument — exactly what RECOMP_CALL leaves behind. If it is unusable (0, unaligned,
 *     unreasonably small) the runner carves its own block from the guest heap instead;
 *   - the stack page(s) around esp are preloaded with a fixed pattern (see STACK_PATTERN) so a
 *     body that reads or writes [esp+k] has the same input bytes as the emulated one;
 *   - with the `heap` argument, a window of mapped guest memory (HEAP_BASE..+HEAP_BYTES) is
 *     filled with pointer-shaped words before the seeds are applied, so a body that chases a
 *     loaded pointer dereferences synthetic-but-mapped memory on both sides instead of faulting;
 *   - `seed_addr/seed_val` pairs are written into guest memory (MEM32) after that preload and
 *     before the call, which is what gives a differential signal for functions that only read an
 *     absolute data word (that word is 0 in the image, so unseeded agreement would be vacuous);
 *   - with the `memhash` mode the CRC-32 of the whole mapped image is appended (before and after
 *       the call), which makes it a complete memory-state comparison: any write anywhere in the
 *       image shows up whether or not the driver thought to dump that address. One test per
 *       process then, because host memory accumulates writes across tests;
 *   - `hashonly` maps the image, prints its hash and exits — used to confirm the driver's
 *       emulator-side memory model reproduces the host mapping before any test runs.
 *   - `dump_addr` words are read back after the call and appended to the result line, giving
 *     store-shaped functions an observable result beyond EAX.
 *
 * Output CSV, one line per test:
 *
 *   func_va,test_index,eax,esp_delta,ecx,edx,ebx,ebp,esi,edi[,dump0,dump1,...]
 *
 * The whole visible guest state is reported, not just EAX: the lift writes registers straight
 * into g_ecx/g_ebx/..., so a translation that forgets (or invents) a register write shows up as
 * a difference even when EAX happens to agree.
 *
 * Nothing here emulates x86 and the Windows binary is never executed: the code that runs is the
 * lifted host C, invoked directly through recomp_lookup() because hle_call_guest() resets the
 * register file on entry (see the trap note in docs/PC_RECOMPILATION_STATUS.md). Reading the
 * whole register file after the call is valid for this build: the spine is compiled with
 * RECOMP_GENERATED_CODE but without RECOMP_LOCAL_REGS, so `eax`/`ecx`/... in a lifted body alias
 * g_eax/g_ecx/... directly. With RECOMP_LOCAL_REGS only the values flushed by RECOMP_REGS_OUT at
 * an exit would be observable.
 *
 * Build next to the rebuilt spine object:
 *   FLAGS="-O1 -std=gnu11 -DRECOMP_GENERATED_CODE -I<pcrecomp>/runtime/recomp32 \
 *          -I<pcrecomp>/runtime/win32hle"
 *   gcc $FLAGS -c <pcrecomp>/runtime/win32hle/pe_loader.c -o pe_loader.o
 *   gcc $FLAGS -c tools/pc_lift_testrunner.c -o runner.o
 *   gcc $FLAGS runner.o pe_loader.o <spine partial .o> -lpthread -lm -o runner
 * Run:  ./runner <reconstructed-image.exe> tests.csv results.csv [memhash|hashonly]
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "win32hle.h"
#include "pe_loader.h"
#include "recomp_types.h"

#define MAX_ARGS 32
#define MAX_SEEDS 64
#define MAX_DUMPS 64
#define MAX_FIELDS (3 + MAX_ARGS + 8 + 2 * MAX_SEEDS + MAX_DUMPS)

/* Must match STACK_PATTERN in tools/pc_lift_emu_diff.py, and MEM32(a) = STACK_PATTERN + (a>>2). */
#define STACK_PATTERN 0xC0FFEE00u

/* The shared synthetic heap (argv[5] == "heap"). Lifted bodies routinely load a pointer out of a
 * global or an argument and chase it; with junk pointer values they segfault, which is why those
 * functions used to be skipped. Filling a window of mapped memory with pointer-shaped words makes
 * every chain of dereferences land back inside the window on BOTH sides, so the body runs and the
 * comparison has something to compare. Values are 32-byte granular so a stray store is still
 * visible in the dump windows, and the whole-image CRC sees anything else.
 * Must match HEAP_BASE / HEAP_BYTES in tools/pc_lift_emu_diff.py. */
#define HEAP_BASE  0x05000000u
#define HEAP_BYTES 0x00040000u

/* Standard reflected CRC-32 (poly 0xEDB88320) — the same function as Python's zlib.crc32, checked
 * against its 0xcbf43926 value for "123456789". Used to compare the whole mapped guest image, so
 * a store the driver did not think to dump cannot go unnoticed. zlib.h is not installed here. */
static uint32_t crc32_tab[256];

static void crc32_init(void) {
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        crc32_tab[i] = c;
    }
}

static uint32_t crc32_of(const void *ptr, size_t n) {
    const uint8_t *b = (const uint8_t *)ptr;
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) c = crc32_tab[(c ^ b[i]) & 0xFFu] ^ (c >> 8);
    return ~c;
}

static uint32_t stack_pattern_fill(uint32_t base, uint32_t bytes) {
    for (uint32_t a = base; a < base + bytes; a += 4u) MEM32(a) = STACK_PATTERN + (a >> 2);
    return bytes;
}

/* Pointer-shaped fill: every word names its own 32-byte-aligned address, which is inside the heap
 * by construction, so a chain of loads keeps hitting mapped memory. (Not HEAP_BASE + something:
 * that would point past the end of the mapping and fault, which is the whole thing to avoid.) Runs
 * of 8 words share a value, so a misplaced store stays visible in a dump window instead of being
 * silently equal on both sides. */
static void heap_pattern_fill(void) {
    for (uint32_t a = HEAP_BASE; a < HEAP_BASE + HEAP_BYTES; a += 4u)
        MEM32(a) = a & ~0x1Fu;
}

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: %s <image.exe> <tests.csv> <results.csv> "
                        "[memhash|hashonly] [heap]\n", argv[0]);
        return 2;
    }
    int memhash = argc > 4 && !strcmp(argv[4], "memhash");
    int hashonly = argc > 4 && !strcmp(argv[4], "hashonly");
    int heap = argc > 5 && !strcmp(argv[5], "heap");
    hle_mem_init();
    pe_image img;
    if (recomp_pe_map(argv[1], &img) != 0) { fprintf(stderr, "map failed\n"); return 3; }

    /* Fail loudly rather than segfaulting inside the fill if the driver and this file ever
     * disagree about where the synthetic heap lives. */
    if (heap && (HEAP_BASE < (uint32_t)img.base
                 || HEAP_BASE + HEAP_BYTES > (uint32_t)img.base + img.span)) {
        fprintf(stderr, "heap window [0x%08X,0x%08X) is outside the mapped image [0x%08X,0x%08X)\n",
                HEAP_BASE, HEAP_BASE + HEAP_BYTES, (uint32_t)img.base,
                (uint32_t)img.base + img.span);
        return 5;
    }

    crc32_init();
    const uint8_t *image_mem = (const uint8_t *)(uintptr_t)((uint32_t)img.base + (uintptr_t)g_mem_base);
    if (hashonly) { printf("%08X\n", crc32_of(image_mem, img.span)); return 0; }

    uint32_t stack_base = hle_va(hle_alloc(4096));
    if (!stack_base) { fprintf(stderr, "cannot carve a guest stack\n"); return 4; }
    uint32_t heap_top = stack_base + 4096u;

    FILE *in = fopen(argv[2], "r");
    if (!in) { fprintf(stderr, "cannot open %s\n", argv[2]); return 2; }
    FILE *out = fopen(argv[3], "w");
    if (!out) { fprintf(stderr, "cannot open %s\n", argv[3]); return 2; }

    char line[4096];
    unsigned long line_no = 0, done = 0, skipped = 0;
    while (fgets(line, sizeof line, in)) {
        line_no++;
        if (line[0] == '#' || line[0] == '\n') continue;
        char *fields[MAX_FIELDS] = {0};
        int nf = 0;
        for (char *t = strtok(line, ",\n"); t && nf < (int)(sizeof fields / sizeof fields[0]); t = strtok(NULL, ",\n"))
            fields[nf++] = t;
        if (nf < 3) { skipped++; continue; }
        uint32_t fva = (uint32_t)strtoul(fields[0], NULL, 0);
        int idx = (int)strtol(fields[1], NULL, 0);
        int nargs = (int)strtol(fields[2], NULL, 0);
        if (nargs < 0 || nargs > MAX_ARGS || nf < 3 + nargs + 8) { skipped++; continue; }
        uint32_t args[MAX_ARGS];
        for (int i = 0; i < nargs; i++) args[i] = (uint32_t)strtoul(fields[3 + i], NULL, 0);
        /* CSV order: eax, ecx, edx, esp, ebx, ebp, esi, edi */
        uint32_t regs[8];
        for (int i = 0; i < 8; i++) regs[i] = (uint32_t)strtoul(fields[3 + nargs + i], NULL, 0);

        recomp_func_t f = recomp_lookup(fva);
        if (!f) {
            fprintf(out, "%08X,%d,NOFUNCTION,0\n", fva, idx);   /* distinct from a lost line */
            fflush(out);
            skipped++; continue;
        }

        /* explicit counts: without them a trailing dump address is indistinguishable from a
         * seed address, which silently turns a compared word into a seed write */
        int pos = 3 + nargs + 8;
        if (nf < pos + 1) { skipped++; continue; }
        int nseed = (int)strtol(fields[pos++], NULL, 0);
        if (nseed < 0 || nseed > MAX_SEEDS || nf < pos + 2 * nseed + 1) { skipped++; continue; }
        uint32_t seed_addr[MAX_SEEDS], seed_val[MAX_SEEDS];
        for (int i = 0; i < nseed; i++) {
            seed_addr[i] = (uint32_t)strtoul(fields[pos + 2 * i], NULL, 0);
            seed_val[i] = (uint32_t)strtoul(fields[pos + 2 * i + 1], NULL, 0);
        }
        pos += 2 * nseed;
        int ndump = (int)strtol(fields[pos++], NULL, 0);
        if (ndump < 0 || ndump > MAX_DUMPS || nf < pos + ndump) { skipped++; continue; }
        uint32_t dump[MAX_DUMPS] = {0};
        for (int i = 0; i < ndump; i++) dump[i] = (uint32_t)strtoul(fields[pos + i], NULL, 0);

        g_eax = regs[0]; g_ecx = regs[1]; g_edx = regs[2];
        g_ebx = regs[4]; g_ebp = regs[5]; g_esi = regs[6]; g_edi = regs[7];

        /* Entry ESP: honour the caller's choice when it is usable, else use our own block. */
        /* NOTE: no local may be named esp/eax/... — recomp_types.h #defines those to g_esp/
         * g_eax, which would silently rewrite the declaration into a shadowing global. */
        uint32_t esp_in = regs[3];
        if (esp_in < img.base || esp_in + 0x1000u > img.base + img.span || (esp_in & 3u))
            esp_in = heap_top - 4u * (uint32_t)(nargs + 2);
        g_esp = esp_in;

        stack_pattern_fill(esp_in & ~0xFFFu, 0x1000u);
        MEM32(esp_in) = RECOMP_RETADDR;
        for (int i = 0; i < nargs; i++) MEM32(esp_in + 4u * (uint32_t)(i + 1)) = args[i];

        if (heap) heap_pattern_fill();   /* before the seeds, so a seed wins — mirrors run_emu */
        for (int i = 0; i < nseed; i++) MEM32(seed_addr[i]) = seed_val[i];

        uint32_t pre = memhash ? crc32_of(image_mem, img.span) : 0u;
        f();
        uint32_t post = memhash ? crc32_of(image_mem, img.span) : 0u;

        fprintf(out, "%08X,%d,%08X,%08X,%08X,%08X,%08X,%08X,%08X,%08X",
                fva, idx, g_eax, (uint32_t)(g_esp - esp_in),
                g_ecx, g_edx, g_ebx, g_ebp, g_esi, g_edi);
        for (int i = 0; i < ndump; i++) fprintf(out, ",%08X", MEM32(dump[i]));
        if (memhash) fprintf(out, ",%08X,%08X", pre, post);
        fputc('\n', out);
        fflush(out);        /* a fault in the next test must not swallow this line */
        done++;
        if (done % 500 == 0) fprintf(stderr, "[runner] %lu tests\n", done);
    }
    fprintf(stderr, "[runner] done=%lu skipped=%lu\n", done, skipped);
    fclose(in);
    fclose(out);
    return 0;
}
