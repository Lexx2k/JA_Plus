; Stage 1 experiment: glue between the 64-bit C host and the translated game (SR x64 output).
; Register model of SR's x64 output: eax, ebx, ecx, edx, esi, edi, ebp are the guest registers,
; r11d is the guest stack pointer (a 32-bit address), r8-r10 are scratch, rsp stays on the host
; stack inside one frame made by SECTION_PROLOG, and the slot [rsp+FIRST_PARAMETER_OFFSET] of
; that frame holds the _stack pointer the frame was entered with (SR's x64-support files use it).

%include "x64inc.inc"

extern guest_entry
extern x86_int
extern HostTick64

global RunGuest
global CallGuest
global SR_CheckTimer
global ja_int386_dispatch
global ja_int386_vector

%macro PROLOG 0
        SECTION_PROLOG
        mov [rsp+FIRST_PARAMETER_OFFSET], rcx ; _stack pointer into the reserved slot
        mov r11d, [rcx]                       ; guest stack pointer
%endm

%macro EPILOG 0
        mov rcx, [rsp+FIRST_PARAMETER_OFFSET]
        mov [rcx], r11d
        SECTION_EPILOG
%endm

section .text code align=16

; void RunGuest(_stack *stack)
align 16
RunGuest:
        PROLOG
        xor eax, eax
        xor ebx, ebx
        xor ecx, ecx
        xor edx, edx
        xor esi, esi
        xor edi, edi
        xor ebp, ebp
        cld
        CALL guest_entry
        EPILOG

; void CallGuest(_stack *stack, uint32_t address, const uint32_t regs[4], uint32_t stack_argument)
; regs = eax, ebx, ecx, edx
align 16
CallGuest:
        PROLOG
        mov r10d, edx
        mov eax, [r8]
        mov ebx, [r8+4]
        mov ecx, [r8+8]
        mov edx, [r8+12]
        xor esi, esi
        xor edi, edi
        xor ebp, ebp
        cld
        PUSH32 r9d
        CALL r10
        lea r11d, [r11d+4]
        EPILOG

; Called with a native "call" from the translated code (ACTION_* macros). rsp = frame - 8.
; Keeps every guest register and the flags, like the 32-bit host's SR_CheckTimer.
align 16
SR_CheckTimer:
        pushfq
        cmp dword [ja_checks_off], 0   ; benchmark aid: skip the host tick
        jne .skip
        PUSHAD
        mov r10, [rsp+FIRST_PARAMETER_OFFSET+16]
        mov [r10], r11d
        mov ecx, [rsp+8]            ; return address = guest program position
        cld
        sub rsp, 32
        call HostTick64
        add rsp, 32
        mov r10, [rsp+FIRST_PARAMETER_OFFSET+16]
        mov r11d, [r10]
        POPAD
.skip:
        popfq
        ret

; The translated int386 "returns" here (see instruction_replacements.sci, loc_85D4A / loc_85DF0).
align 16
ja_int386_dispatch:
        mov r9d, [ja_int386_vector]
        CALL x86_int
        RET

; Host functions the translated code jumps to in place of the sound library (AIL) entry points.
; They are entered like a cdecl guest function: [r11d] = return address, arguments above it.
; The C function gets a pointer to the arguments and returns the value for eax.
%macro host_thunk 2
extern %2
global %1
align 16
%1:
        mov r10, [rsp+FIRST_PARAMETER_OFFSET]
        mov [r10], r11d
        lea ecx, [r11d+4]
        cld
        call %2
        mov r10, [rsp+FIRST_PARAMETER_OFFSET]
        mov r11d, [r10]
        RET
%endmacro

host_thunk win_register_timer, HostRegisterTimer
host_thunk win_set_timer_period, HostSetTimerPeriod
host_thunk win_set_timer_frequency, HostSetTimerFrequency
host_thunk win_start_timer, HostStartTimer
host_thunk win_release_timer, HostReleaseTimer
host_thunk win_audio_shutdown, HostAudioNothing
host_thunk win_install_digital, HostAudioDriver
host_thunk win_install_midi, HostAudioDriver
host_thunk win_alloc_sample, HostAudioHandle
host_thunk win_init_sample, HostAudioNothing
host_thunk win_sample_address, HostAudioNothing
host_thunk win_sample_type, HostAudioNothing
host_thunk win_start_sample, HostAudioNothing
host_thunk win_end_sample, HostAudioNothing
host_thunk win_sample_rate, HostAudioNothing
host_thunk win_sample_volume, HostAudioNothing
host_thunk win_sample_loops, HostAudioNothing
host_thunk win_sample_status, HostAudioDone
host_thunk win_sample_ready, HostAudioMinusOne
host_thunk win_sample_load, HostAudioNothing
host_thunk win_digital_volume, HostAudioNothing
host_thunk win_midi_volume, HostAudioNothing
host_thunk win_alloc_sequence, HostAudioHandle
host_thunk win_init_sequence, HostAudioOne
host_thunk win_start_sequence, HostAudioNothing
host_thunk win_end_sequence, HostAudioNothing
host_thunk win_sequence_volume, HostAudioNothing
host_thunk win_sequence_status, HostAudioDone
host_thunk win_sequence_position, HostAudioNothing

section .data data align=4
ja_int386_vector: dd 0
global ja_checks_off
ja_checks_off: dd 0

; HOST_HOOK (macros.inc): native call from the translated code, r10 = C function
; "void hook(Registers *r)". rsp = frame - 8 on entry.
section .text
global ja_host_hook
align 16
ja_host_hook:
        PUSHFD
        PUSHAD
        mov r8, [rsp+FIRST_PARAMETER_OFFSET+8]
        mov [r8], r11d
        mov ecx, r11d               ; Registers block on the guest stack
        cld
        sub rsp, 40
        call r10
        add rsp, 40
        mov r8, [rsp+FIRST_PARAMETER_OFFSET+8]
        mov r11d, [r8]
        POPAD
        POPFD
        ret

; void CallGuestPlain(_stack *stack, uint32_t address, const uint32_t regs[4])
; Like CallGuest but pushes nothing except the return address (the caller prepared the guest stack).
global CallGuestPlain
align 16
CallGuestPlain:
        PROLOG
        mov r10d, edx
        mov eax, [r8]
        mov ebx, [r8+4]
        mov ecx, [r8+8]
        mov edx, [r8+12]
        cld
        CALL r10
        EPILOG
