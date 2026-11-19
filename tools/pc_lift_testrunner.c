/*
 * pc_lift_testrunner.c — drive lifted functions with explicit guest state and dump results.
 *
 * Companion to tools/pc_lift_emu_diff.py. Each line of the input CSV is
 *
 *   func_va,test_index,nargs,a0..aN,eax,ecx,edx,esp,ebx,ebp,esi,edi[,seed_addr,seed_val]...
 *
 * Trailing `addr,value` pairs are written into guest memory (MEM32) immediately before the call.
 * That is what gives a differential test signal for functions whose only job is to read an
 * absolute data word: without it both sides read whatever happens to be in the image (usually 0)
 * and agreement would be vacuous.
 *
 * (hex/decimal accepted). The `esp` column is advisory: the runner takes its own guest stack
 * block from the guest heap so the frame is always writable, pushes the args and a
 * RECOMP_RETADDR sentinel there, and calls the function directly. The runner sets the guest register
 * file, calls the lifted function directly, and writes
 *
 *   func_va,test_index,eax_after,esp_after
 *
 * to the output CSV. Nothing is emulated and the Windows binary is never executed: the code
 * under test is the lifted host C.
 *
 * Build next to the rebuilt spine object:
 *   FLAGS="-O1 -std=gnu11 -DRECOMP_GENERATED_CODE -I<pcrecomp>/runtime/recomp32 \
 *          -I<pcrecomp>/runtime/win32hle"
 *   gcc $FLAGS -c <pcrecomp>/runtime/win32hle/pe_loader.c -o pe_loader.o
 *   gcc $FLAGS -c tools/pc_lift_testrunner.c -o runner.o
 *   gcc $FLAGS runner.o pe_loader.o <spine partial .o> -lpthread -lm -o runner
 * Run:  ./runner <reconstructed-image.exe> tests.csv results.csv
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
#define MAX_SEEDS 8
#define MAX_FIELDS (3 + MAX_ARGS + 8 + 2 * MAX_SEEDS)

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: %s <image.exe> <tests.csv> <results.csv>\n", argv[0]);
        return 2;
    }
    hle_mem_init();
    pe_image img;
    if (recomp_pe_map(argv[1], &img) != 0) { fprintf(stderr, "map failed\n"); return 3; }

    uint32_t stack_base = hle_va(hle_alloc(4096));
    if (!stack_base) { fprintf(stderr, "cannot carve a guest stack\n"); return 4; }
    uint32_t stack_top = stack_base + 4096u;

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
        for (char *t = strtok(line, ","); t && nf < (int)(sizeof fields / sizeof fields[0]); t = strtok(NULL, ","))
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
        if (!f) { fprintf(out, "%08X,%d,MISSING,0\n", fva, idx); skipped++; continue; }

        g_eax = regs[0]; g_ecx = regs[1]; g_edx = regs[2];
        g_ebx = regs[4]; g_ebp = regs[5]; g_esi = regs[6]; g_edi = regs[7];
        /* our own writable guest stack; regs[3] (the CSV esp) is advisory only */
        g_esp = stack_top - 4u * (uint32_t)(nargs + 2);
        uint32_t esp0 = g_esp;

        /* stdcall-ish frame: args above the return address, as RECOMP_CALL leaves them */
        for (int i = nargs - 1; i >= 0; i--) PUSH32(g_esp, args[i]);
        PUSH32(g_esp, RECOMP_RETADDR);
        uint32_t esp_at_entry = g_esp;

        /* deterministic pre-state: seed words written right before the call (see header) */
        uint32_t nseed = ((uint32_t)nf - (3u + (uint32_t)nargs + 8u)) / 2u;
        if (nseed > MAX_SEEDS) nseed = MAX_SEEDS;
        for (uint32_t i = 0; i < nseed; i++) {
            uint32_t a = (uint32_t)strtoul(fields[3 + nargs + 8 + 2 * i], NULL, 0);
            uint32_t v = (uint32_t)strtoul(fields[3 + nargs + 9 + 2 * i], NULL, 0);
            MEM32(a) = v;
        }

        f();

        fprintf(out, "%08X,%d,%08X,%08X\n", fva, idx, g_eax, (uint32_t)(g_esp - esp_at_entry));
        done++;
        if (done % 500 == 0) fprintf(stderr, "[runner] %lu tests\n", done);
    }
    fprintf(stderr, "[runner] done=%lu skipped=%lu\n", done, skipped);
    fclose(in);
    fclose(out);
    return 0;
}
