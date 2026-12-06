/* Stage 1 ptrofs: copy of llasm-run\glue.c for the llasm -ptrofs build (host-ptrofs.c). Changes marked "ptrofs:".
   Compile with /DPTROFS_64BIT /Dnullptr=0 so llasm_cpu.h maps REG2PTR/PTR2REG through cpu->_pointer_offset.

   Stage 1: glue between host64.c (unchanged C host of the x64 experiment) and the llasm build of the game.
   host64.c calls RunGuest/CallGuest and gets SR_CheckTimer, interrupts, ports and the sound-library
   thunks exactly as with the x64 build; here they are implemented on SR's llasm CPU block (llasm_cpu.h).
   (ptrofs: guest addresses are offsets from cpu->_pointer_offset; the direct build kept them below 2 GB.) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "llasm_cpu.h"

typedef struct { void *esp_; void *stack_bottom_, *stack_top_; } _stack;   /* host64.c's _stack */
extern uint8_t stack_start;
extern void HostTick64(uint32_t guest_pc);
extern void CCALL x86_int(CPU, uint32_t intno);
uint32_t ja_int386_vector, ja_checks_off;
char ll_dummy_sprintf, ll_dummy_remap;   /* host64.c's benchmark is not used in this build */

static _cpu the_cpu;
static _cpu *const cpu_ptr = &the_cpu;
static uint64_t guest_calls_ll;

/* ptrofs: called by host-ptrofs.c once the guest window is reserved. Sets the offset in the CPU block and
   runs llasm's pointer initializer: with -ptrofs every address stored in the game's data segments
   (daddr) is 0 in the image and is written as (host address - offset) here. */
extern void (*ptr_initialize_pointers)(uint64_t pointer_offset);
void glue_set_pointer_offset(uint64_t offset)
{
    the_cpu._pointer_offset = offset;
    if (!ptr_initialize_pointers) { fprintf(stderr, "llasm glue: no ptr_initialize_pointers\n"); exit(106); }
    ptr_initialize_pointers(offset);
}

EXTERNC void SR_CheckTimer(void) { if (!ja_checks_off) HostTick64(0); }
EXTERNC void CCALL ja_int386_dispatch(CPU) { x86_int(cpu, ja_int386_vector); }

/* fpatan / frndint are not in SR's x87 support (llasm_float.c); same stack layout as there */
#define ST(i) cpu->_st[(cpu->_st_top + (i)) & 7]
EXTERNC void CCALL ja_x87_fpatan_void(CPU) { ST(1) = atan2(ST(1), ST(0)); cpu->_st_top = (cpu->_st_top + 1) & 7; }
EXTERNC void CCALL ja_x87_frndint_void(CPU)
{
    double v = ST(0);
    switch ((cpu->_st_cw >> 10) & 3) {
    case 0: v = nearbyint(v); break;
    case 1: v = floor(v); break;
    case 2: v = ceil(v); break;
    default: v = trunc(v); break;
    }
    ST(0) = v;
}

/* Tile programs: DAT\TILESn.DAT (loaded to loc_A8C48, item icons at loc_A6C48) holds x86 machine code that
   draws one tile: mov byte/word/dword [edi+disp], imm / add edi, ebx / ret. The x64 build runs it in place;
   in an llasm build it cannot run natively, so loc_52DC8's "call esi" (instruction_replacements.sci) calls
   this interpreter instead. Guest registers: esi = program, edi = destination, ebx = row stride. */
EXTERNC void CCALL ja_tile_program(CPU)
{
    const uint8_t *p = (const uint8_t *)REG2PTR(esi);
    uint32_t dst = edi;
    for (unsigned int steps = 0; steps < 100000; ++steps) {
        unsigned int size = 0;
        int32_t disp;
        if (p[0] == 0xc3) { edi = dst; return; }
        if ((p[0] == 0x03 && p[1] == 0xfb) || (p[0] == 0x01 && p[1] == 0xdf)) { dst += ebx; p += 2; continue; }
        if (p[0] == 0xc6) { size = 1; p += 1; }
        else if (p[0] == 0xc7) { size = 4; p += 1; }
        else if (p[0] == 0x66 && p[1] == 0xc7) { size = 2; p += 2; }
        else break;
        switch (p[0]) {
        case 0x07: disp = 0; p += 1; break;
        case 0x47: disp = (int8_t)p[1]; p += 2; break;
        case 0x87: disp = (int32_t)(p[1] | (p[2] << 8) | (p[3] << 16) | ((uint32_t)p[4] << 24)); p += 5; break;
        default: goto unknown;
        }
        uint8_t *target = (uint8_t *)REG2PTR(dst + disp);
        if (size == 1) *target = p[0];
        else if (size == 2) memcpy(target, p, 2);
        else memcpy(target, p, 4);
        p += size;
    }
unknown:
    fprintf(stderr, "llasm glue: unsupported tile program byte %02X %02X at %08X (program %08X)\n",
            p[0], p[1], PTR2REG(p), esi);
    exit(105);
}

/* sound-library and timer thunks: cdecl guest functions, [esp] = return address, arguments above it */
extern uint32_t HostRegisterTimer(const uint32_t *args);
EXTERNC void CCALL thunk_win_register_timer(CPU) { eax = HostRegisterTimer((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostSetTimerPeriod(const uint32_t *args);
EXTERNC void CCALL thunk_win_set_timer_period(CPU) { eax = HostSetTimerPeriod((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostSetTimerFrequency(const uint32_t *args);
EXTERNC void CCALL thunk_win_set_timer_frequency(CPU) { eax = HostSetTimerFrequency((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostStartTimer(const uint32_t *args);
EXTERNC void CCALL thunk_win_start_timer(CPU) { eax = HostStartTimer((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostReleaseTimer(const uint32_t *args);
EXTERNC void CCALL thunk_win_release_timer(CPU) { eax = HostReleaseTimer((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioNothing(const uint32_t *args);
EXTERNC void CCALL thunk_win_audio_shutdown(CPU) { eax = HostAudioNothing((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioDriver(const uint32_t *args);
EXTERNC void CCALL thunk_win_install_digital(CPU) { eax = HostAudioDriver((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioDriver(const uint32_t *args);
EXTERNC void CCALL thunk_win_install_midi(CPU) { eax = HostAudioDriver((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioHandle(const uint32_t *args);
EXTERNC void CCALL thunk_win_alloc_sample(CPU) { eax = HostAudioHandle((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioNothing(const uint32_t *args);
EXTERNC void CCALL thunk_win_init_sample(CPU) { eax = HostAudioNothing((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioNothing(const uint32_t *args);
EXTERNC void CCALL thunk_win_sample_address(CPU) { eax = HostAudioNothing((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioNothing(const uint32_t *args);
EXTERNC void CCALL thunk_win_sample_type(CPU) { eax = HostAudioNothing((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioNothing(const uint32_t *args);
EXTERNC void CCALL thunk_win_start_sample(CPU) { eax = HostAudioNothing((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioNothing(const uint32_t *args);
EXTERNC void CCALL thunk_win_end_sample(CPU) { eax = HostAudioNothing((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioNothing(const uint32_t *args);
EXTERNC void CCALL thunk_win_sample_rate(CPU) { eax = HostAudioNothing((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioNothing(const uint32_t *args);
EXTERNC void CCALL thunk_win_sample_volume(CPU) { eax = HostAudioNothing((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioNothing(const uint32_t *args);
EXTERNC void CCALL thunk_win_sample_loops(CPU) { eax = HostAudioNothing((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioDone(const uint32_t *args);
EXTERNC void CCALL thunk_win_sample_status(CPU) { eax = HostAudioDone((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioMinusOne(const uint32_t *args);
EXTERNC void CCALL thunk_win_sample_ready(CPU) { eax = HostAudioMinusOne((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioNothing(const uint32_t *args);
EXTERNC void CCALL thunk_win_sample_load(CPU) { eax = HostAudioNothing((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioNothing(const uint32_t *args);
EXTERNC void CCALL thunk_win_digital_volume(CPU) { eax = HostAudioNothing((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioNothing(const uint32_t *args);
EXTERNC void CCALL thunk_win_midi_volume(CPU) { eax = HostAudioNothing((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioHandle(const uint32_t *args);
EXTERNC void CCALL thunk_win_alloc_sequence(CPU) { eax = HostAudioHandle((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioOne(const uint32_t *args);
EXTERNC void CCALL thunk_win_init_sequence(CPU) { eax = HostAudioOne((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioNothing(const uint32_t *args);
EXTERNC void CCALL thunk_win_start_sequence(CPU) { eax = HostAudioNothing((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioNothing(const uint32_t *args);
EXTERNC void CCALL thunk_win_end_sequence(CPU) { eax = HostAudioNothing((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioNothing(const uint32_t *args);
EXTERNC void CCALL thunk_win_sequence_volume(CPU) { eax = HostAudioNothing((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioDone(const uint32_t *args);
EXTERNC void CCALL thunk_win_sequence_status(CPU) { eax = HostAudioDone((const uint32_t *)REG2PTR(esp + 4)); }
extern uint32_t HostAudioNothing(const uint32_t *args);
EXTERNC void CCALL thunk_win_sequence_position(CPU) { eax = HostAudioNothing((const uint32_t *)REG2PTR(esp + 4)); }

/* the translated procedures the host may call (global aliases): fastcc symbol for the address, c_ wrapper to call */
extern void guest_entry(void); extern void c_guest_entry(_cpu *cpu);
extern void guest_mouse_handler(void); extern void c_guest_mouse_handler(_cpu *cpu);
extern void guest_timer_callback_10ms(void); extern void c_guest_timer_callback_10ms(_cpu *cpu);
extern void guest_timer_callback_2500us(void); extern void c_guest_timer_callback_2500us(_cpu *cpu);
extern void guest_timer_title_callback(void); extern void c_guest_timer_title_callback(_cpu *cpu);
extern void title_callback_1(void); extern void c_title_callback_1(_cpu *cpu);
extern void title_callback_2(void); extern void c_title_callback_2(_cpu *cpu);
extern void title_callback_3(void); extern void c_title_callback_3(_cpu *cpu);
extern void title_callback_4(void); extern void c_title_callback_4(_cpu *cpu);
extern void title_callback_5(void); extern void c_title_callback_5(_cpu *cpu);
extern void title_palette_callback(void); extern void c_title_palette_callback(_cpu *cpu);
extern void title_palette_alternate_callback(void); extern void c_title_palette_alternate_callback(_cpu *cpu);
extern void indirect_title_resource_entry(void); extern void c_indirect_title_resource_entry(_cpu *cpu);
extern void indirect_output_entry(void); extern void c_indirect_output_entry(_cpu *cpu);
extern void ja_retrace_done(void); extern void c_ja_retrace_done(_cpu *cpu);
static const struct { void (*address)(void); void (*call)(_cpu *); const char *name; } entries[] = {
    { guest_entry, c_guest_entry, "guest_entry" },
    { guest_mouse_handler, c_guest_mouse_handler, "guest_mouse_handler" },
    { guest_timer_callback_10ms, c_guest_timer_callback_10ms, "guest_timer_callback_10ms" },
    { guest_timer_callback_2500us, c_guest_timer_callback_2500us, "guest_timer_callback_2500us" },
    { guest_timer_title_callback, c_guest_timer_title_callback, "guest_timer_title_callback" },
    { title_callback_1, c_title_callback_1, "title_callback_1" },
    { title_callback_2, c_title_callback_2, "title_callback_2" },
    { title_callback_3, c_title_callback_3, "title_callback_3" },
    { title_callback_4, c_title_callback_4, "title_callback_4" },
    { title_callback_5, c_title_callback_5, "title_callback_5" },
    { title_palette_callback, c_title_palette_callback, "title_palette_callback" },
    { title_palette_alternate_callback, c_title_palette_alternate_callback, "title_palette_alternate_callback" },
    { indirect_title_resource_entry, c_indirect_title_resource_entry, "indirect_title_resource_entry" },
    { indirect_output_entry, c_indirect_output_entry, "indirect_output_entry" },
    { ja_retrace_done, c_ja_retrace_done, "ja_retrace_done" },
};

static void call_address(uint32_t address)
{
    _cpu *cpu = cpu_ptr;   /* ptrofs: PTR2REG needs the cpu block */
    for (unsigned int i = 0; i < sizeof(entries) / sizeof(entries[0]); ++i)
        if (PTR2REG(entries[i].address) == address)   /* ptrofs: guest address of the procedure */ { entries[i].call(cpu_ptr); return; }
    fprintf(stderr, "llasm glue: no entry for guest address %08X\n", address);
    exit(104);
}

static void init_cpu(void)
{
    _cpu *cpu = cpu_ptr;
    cpu->stack_top = &stack_start;
    cpu->_st_top = 0;
    cpu->_st_sw_cond = 0;
    cpu->_st_cw = 0x037f;
    eflags = 0x3202;
}

void RunGuest(_stack *stack)
{
    _cpu *cpu = cpu_ptr;
    init_cpu();
    esp = PTR2REG(stack->esp_);
    eax = ebx = ecx = edx = esi = edi = ebp = 0;
    c_guest_entry(cpu);
}

static void call_guest(uint32_t address, const uint32_t regs[4], int push, uint32_t stack_argument)
{
    _cpu *cpu = cpu_ptr;
    uint32_t saved[9] = { eax, ebx, ecx, edx, esi, edi, ebp, esp, eflags };
    eax = regs[0]; ebx = regs[1]; ecx = regs[2]; edx = regs[3];
    esi = edi = ebp = 0;
    eflags = 0x3202;
    if (push) { esp -= 4; *(uint32_t *)REG2PTR(esp) = stack_argument; }
    ++guest_calls_ll;
    call_address(address);
    eax = saved[0]; ebx = saved[1]; ecx = saved[2]; edx = saved[3];
    esi = saved[4]; edi = saved[5]; ebp = saved[6]; esp = saved[7]; eflags = saved[8];
}

void CallGuest(_stack *stack, uint32_t address, const uint32_t regs[4], uint32_t stack_argument)
{
    (void)stack;
    call_guest(address, regs, 1, stack_argument);
}

void CallGuestPlain(_stack *stack, uint32_t address, const uint32_t regs[4])
{
    (void)stack;
    call_guest(address, regs, 0, 0);
}
