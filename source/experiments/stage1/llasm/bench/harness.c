/* Stage 1: micro-benchmark of the llasm build (SR llasm listing -> llasm.js -> clang -O2, x86-64 Windows).
   Calls two translated game functions directly from C, as host64.c's JA_BENCH does for the x64 build:
   the game's sprintf (loc_75668) and the palette-remap loop (loc_52481) over a 320x200 picture.
   Everything else the translated code refers to is a stub that stops the program if it is reached.
   Direct-pointer mode (-m64 without -ptrofs): guest addresses are host addresses, so the exe is linked
   at 0x10000000 below 2 GB and the buffers are static. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "llasm_cpu.h"

extern void c_guest_sprintf(_cpu *cpu);
extern void c_guest_remap_rect(_cpu *cpu);
extern uint8_t stack_start;
uint32_t X86_InterruptFlag = 1;
static uint64_t checks;
void SR_CheckTimer(void) { ++checks; }

static _cpu the_cpu;
static double now_ms(void) { LARGE_INTEGER c, f; QueryPerformanceCounter(&c); QueryPerformanceFrequency(&f); return c.QuadPart * 1000.0 / f.QuadPart; }

static void call_cdecl(void (*proc)(_cpu *), const uint32_t *args, unsigned int count)
{
    _cpu *cpu = &the_cpu;
    uint32_t saved = esp;
    esp -= 4 * count;
    memcpy(REG2PTR(esp), args, 4 * count);
    proc(cpu);
    esp = saved;
}

int main(void)
{
    _cpu *cpu = &the_cpu;
    static char buffer[256];
    static const char format[] = "%d %s %x %5d|%c";
    static const char text[] = "hello";
    static unsigned char table[512], picture[64000];
    cpu->stack_top = &stack_start;
    cpu->_st_cw = 0x037f;
    esp = PTR2REG(&stack_start);
    eflags = 0x3202;
    uint32_t args[7] = { PTR2REG(buffer), PTR2REG(format), 123456, PTR2REG(text), 0xBEEF, 42, 'z' };
    unsigned int sprintf_calls = 3000000, remap_passes = 4000;
    double t0 = now_ms();
    for (unsigned int i = 0; i < sprintf_calls; ++i) call_cdecl(c_guest_sprintf, args, 7);
    double t1 = now_ms();
    printf("llasm sprintf: %u calls in %.1f ms = %.1f ns per call (%llu timer checks), result \"%s\"\n",
           sprintf_calls, t1 - t0, (t1 - t0) * 1e6 / sprintf_calls, (unsigned long long)checks, buffer);
    unsigned char *remap = (unsigned char *)(((uintptr_t)table + 255) & ~(uintptr_t)255);
    for (unsigned int i = 0; i < 256; ++i) remap[i] = (unsigned char)(255 - i);
    for (unsigned int i = 0; i < 64000; ++i) picture[i] = (unsigned char)(i * 7);
    uint32_t rect[5] = { PTR2REG(picture), 320, 200, 320, PTR2REG(remap) };
    uint64_t c0 = checks;
    double t2 = now_ms();
    for (unsigned int i = 0; i < remap_passes; ++i) call_cdecl(c_guest_remap_rect, rect, 5);
    double t3 = now_ms();
    unsigned int sum = 0;
    for (unsigned int i = 0; i < 64000; ++i) sum += picture[i];
    printf("llasm remap_rect: %u x 64000 pixels in %.1f ms = %.2f ns per pixel (%llu timer checks), checksum %u\n",
           remap_passes, t3 - t2, (t3 - t2) * 1e6 / remap_passes / 64000, (unsigned long long)(checks - c0), sum);
    return 0;
}
