bits 32
; Win32 names (leading underscore). For ELF (Linux), the build pre-includes a file that maps each
; _name to name (cmake/elf-names.cmake), the same file the listing gets.
%ifidn __OUTPUT_FORMAT__, elf32
section .note.GNU-stack noalloc noexec nowrite progbits
section .text progbits alloc exec nowrite align=16
%else
section .text code align=16
%endif
global _RunGuest
global SR_CheckTimer
global _host_timer_checkpoint
global host_hook_thunk
global _host_guest_call
extern _guest_entry
extern _stack_start
extern _guest_mouse_handler
extern _mouse_delivery
extern _guest_timer_callback
extern _guest_timer_active
extern _HostRegisterTimer
extern _HostSetTimerPeriod
extern _HostSetTimerFrequency
extern _HostStartTimer
extern _HostReleaseTimer
extern _HostAudioShutdown
extern _HostGameExit
extern _HostInstallDigital
extern _HostInstallMidi
extern _HostAllocateSample
extern _HostInitSample
extern _HostSetSampleAddress
extern _HostSetSampleType
extern _HostStartSample
extern _HostEndSample
extern _HostSetSampleRate
extern _HostSetSampleVolume
extern _HostSetSampleLoops
extern _HostSampleStatus
extern _HostSampleBufferReady
extern _HostLoadSampleBuffer
extern _HostSetDigitalVolume
extern _HostSetMidiVolume
extern _HostAllocateSequence
extern _HostInitSequence
extern _HostStartSequence
extern _HostEndSequence
extern _HostSetSequenceVolume
extern _HostSequenceStatus
extern _HostSequencePosition
extern _HostTickImpl
extern _X86_InterruptProcedureImpl
extern _X86_InPortProcedureImpl
extern _X86_OutPortProcedureImpl
extern _X86_ReadMemProcedureImpl
extern _X86_WriteMemProcedureImpl

; Win32 and the C runtime need more stack than the translated DOS program reserved.
%macro host_call 3
global %1
%1:
    push ebx
    mov ebx, esp
    mov esp, [host_stack]
    and esp, -16
    sub esp, ((4 - (%3 & 3)) & 3) * 4
    %assign arg %3
    %rep %3
    push dword [ebx + 4 + 4 * arg]
    %assign arg arg - 1
    %endrep
    cld
    call %2
    mov esp, ebx
    pop ebx
    ret
%endmacro

host_call _HostTick, _HostTickImpl, 1
host_call _X86_InterruptProcedure, _X86_InterruptProcedureImpl, 2
host_call _X86_InPortProcedure, _X86_InPortProcedureImpl, 2
host_call _X86_OutPortProcedure, _X86_OutPortProcedureImpl, 3
host_call _X86_ReadMemProcedure, _X86_ReadMemProcedureImpl, 2
host_call _X86_WriteMemProcedure, _X86_WriteMemProcedureImpl, 3
host_call win_register_timer, _HostRegisterTimer, 1
host_call win_set_timer_period, _HostSetTimerPeriod, 2
host_call win_set_timer_frequency, _HostSetTimerFrequency, 2
host_call win_start_timer, _HostStartTimer, 1
host_call win_release_timer, _HostReleaseTimer, 1
host_call win_audio_shutdown, _HostAudioShutdown, 0
host_call win_exit_game, _HostGameExit, 1
host_call win_install_digital, _HostInstallDigital, 2
host_call win_install_midi, _HostInstallMidi, 2
host_call win_alloc_sample, _HostAllocateSample, 1
host_call win_init_sample, _HostInitSample, 1
host_call win_sample_address, _HostSetSampleAddress, 3
host_call win_sample_type, _HostSetSampleType, 3
host_call win_start_sample, _HostStartSample, 1
host_call win_end_sample, _HostEndSample, 1
host_call win_sample_rate, _HostSetSampleRate, 2
host_call win_sample_volume, _HostSetSampleVolume, 2
host_call win_sample_loops, _HostSetSampleLoops, 2
host_call win_sample_status, _HostSampleStatus, 1
host_call win_sample_ready, _HostSampleBufferReady, 1
host_call win_sample_load, _HostLoadSampleBuffer, 4
host_call win_digital_volume, _HostSetDigitalVolume, 2
host_call win_midi_volume, _HostSetMidiVolume, 2
host_call win_alloc_sequence, _HostAllocateSequence, 1
host_call win_init_sequence, _HostInitSequence, 3
host_call win_start_sequence, _HostStartSequence, 1
host_call win_end_sequence, _HostEndSequence, 1
host_call win_sequence_volume, _HostSetSequenceVolume, 3
host_call win_sequence_status, _HostSequenceStatus, 1
host_call win_sequence_position, _HostSequencePosition, 3

_RunGuest:
    pushad
    mov [host_stack], esp
    mov esp, _stack_start
    push dword guest_return
    xor eax, eax
    xor ebx, ebx
    xor ecx, ecx
    xor edx, edx
    xor esi, esi
    xor edi, edi
    xor ebp, ebp
    cld
    jmp _guest_entry
guest_return:
    mov esp, [host_stack]
    popad
    ret

; HOST_HOOK HookName (source\listing\host-hooks.inc): push dword _HookName, call host_hook_thunk.
; Calls the C function with a pointer to the saved registers (HookRegs, source\host\host-hook.h)
; on the hook stack, then restores every register and the flags from that block. A hook reached
; while a hook is already running (its C code called game code) stays on the stack in use.
host_hook_thunk:
    pushfd
    pushad
    mov esi, esp
    cmp dword [hook_depth], 0
    jnz .inside
    mov esp, host_hook_stack + HOOK_STACK_SIZE
.inside:
    inc dword [hook_depth]
    and esp, -16
    sub esp, 12
    push esi
    cld
    call [esi + 40]
    dec dword [hook_depth]
    mov esp, esi
    popad
    popfd
    ret 4
; void host_guest_call(HookRegs *r, uint32_t routine, unsigned count, const uint32_t *args)
; (source\host\host-hook.h) Called from C, usually from a hook: calls a routine of the game with
; eax, ebx, ecx, edx, esi, edi, ebp from r and count stack arguments (args[0] ends up at [esp],
; as the last one the game pushes), then stores the registers and flags the routine returns
; with back into r. Whatever the routine leaves on the stack is dropped.
_host_guest_call:
    push ebp
    mov ebp, esp
    push ebx
    push esi
    push edi
    push dword [guest_call_frame]       ; [ebp - 16]: the frame of an outer call (calls may nest)
    mov [guest_call_frame], ebp
    mov eax, [ebp + 12]
    mov [guest_call_target], eax
    mov ecx, [ebp + 16]
    mov esi, [ebp + 20]
.push:
    test ecx, ecx
    jz .go
    dec ecx
    push dword [esi + ecx * 4]
    jmp .push
.go:
    mov eax, [ebp + 8]
    mov edi, [eax + 0]
    mov esi, [eax + 4]
    mov ebp, [eax + 8]
    mov ebx, [eax + 16]
    mov edx, [eax + 20]
    mov ecx, [eax + 24]
    mov eax, [eax + 28]
    cld
    call [guest_call_target]
    xchg ebp, [guest_call_frame]        ; our frame back; the slot holds the routine's ebp for now
    push eax
    mov eax, [ebp + 8]
    mov [eax + 0], edi
    mov [eax + 4], esi
    pop dword [eax + 28]
    mov edi, [guest_call_frame]
    mov [eax + 8], edi
    mov [eax + 16], ebx
    mov [eax + 20], edx
    mov [eax + 24], ecx
    pushfd
    pop dword [eax + 32]
    lea esp, [ebp - 16]
    pop dword [guest_call_frame]
    pop edi
    pop esi
    pop ebx
    pop ebp
    cld
    ret
; _host_timer_checkpoint: SR_CheckTimer under a name C can use (host-hook.c, host_guest_checkpoint)
_host_timer_checkpoint:
SR_CheckTimer:
    pushfd
    pushad
    cld
    push dword [esp + 36]
    call _HostTick
    add esp, 4
    mov eax, [_guest_timer_callback]
    test eax, eax
    jz .mouse
    mov dword [_guest_timer_callback], 0
    mov dword [_guest_timer_active], 1
    push dword 0
    call eax
    add esp, 4
    mov dword [_guest_timer_active], 0
.mouse:
    mov eax, [_mouse_delivery]
    test eax, eax
    jz .done
    mov dword [_mouse_delivery], 0
    mov ebx, [_mouse_delivery + 4]
    mov ecx, [_mouse_delivery + 8]
    mov edx, [_mouse_delivery + 12]
    call _guest_mouse_handler
.done:
    popad
    popfd
    ret

%ifidn __OUTPUT_FORMAT__, elf32
section .data progbits alloc noexec write align=4
%else
section .data data align=4
%endif
host_stack: dd 0
hook_depth: dd 0
guest_call_frame: dd 0
guest_call_target: dd 0

HOOK_STACK_SIZE equ 0x40000
%ifidn __OUTPUT_FORMAT__, elf32
section .bss nobits alloc noexec write align=16
%else
section .bss bss align=16
%endif
host_hook_stack: resb HOOK_STACK_SIZE
