; Stage 1 experiment: 32-bit twin of startup64.asm, for the speed comparison only.
; Same C host (host64.c); the guest runs on its own stack with the real registers, as in src\host\startup.asm.
bits 32
section .text code align=16
extern _guest_entry
extern x86_int
extern _HostTick64
extern _guest_timer_callback
extern _guest_timer_active
extern _guest_calls
extern _mouse_delivery
extern _guest_mouse_handler
extern _X86_InterruptProcedureImpl
extern _X86_InPortProcedureImpl
extern _X86_OutPortProcedureImpl
extern _X86_ReadMemProcedureImpl
extern _X86_WriteMemProcedureImpl
global _RunGuest
global _CallGuestPlain
global SR_CheckTimer
global ja_int386_dispatch
global _ja_int386_vector

; C functions run on the host stack (the DOS program's stack is too small for Win32 and the C runtime).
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

; sound library stand-ins and timers: C function gets a pointer to the cdecl arguments
%macro host_thunk 2
extern _%2
global %1
%1:
    push ebx
    mov ebx, esp
    lea eax, [esp + 8]
    mov esp, [host_stack]
    and esp, -16
    sub esp, 12
    push eax
    cld
    call _%2
    mov esp, ebx
    pop ebx
    ret
%endmacro

host_call _HostTick, _HostTick64, 1
host_call _X86_InterruptProcedure, _X86_InterruptProcedureImpl, 2
host_call _X86_InPortProcedure, _X86_InPortProcedureImpl, 2
host_call _X86_OutPortProcedure, _X86_OutPortProcedureImpl, 3
host_call _X86_ReadMemProcedure, _X86_ReadMemProcedureImpl, 2
host_call _X86_WriteMemProcedure, _X86_WriteMemProcedureImpl, 3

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

; void RunGuest(_stack *stack)
_RunGuest:
    mov eax, [esp + 4]
    pushad
    mov [host_stack], esp
    mov esp, [eax]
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

; void CallGuestPlain(_stack *stack, uint32_t address, const uint32_t regs[4])  (benchmarks, before RunGuest)
_CallGuestPlain:
    pushad
    mov [host_stack], esp
    mov eax, [esp + 32 + 4]
    mov edi, [esp + 32 + 8]
    mov esi, [esp + 32 + 12]
    mov esp, [eax]
    mov eax, [esi]
    mov ebx, [esi + 4]
    mov ecx, [esi + 8]
    mov edx, [esi + 12]
    cld
    call edi
    mov esp, [host_stack]
    popad
    ret

SR_CheckTimer:
    pushfd
    cmp dword [_ja_checks_off], 0   ; benchmark aid: skip the host tick
    jne .skip
    pushad
    cld
    push dword [esp + 36]
    call _HostTick
    add esp, 4
    mov eax, [_guest_timer_callback]
    test eax, eax
    jz .done
    mov dword [_guest_timer_callback], 0
    mov dword [_guest_timer_active], 1
    inc dword [_guest_calls]
    push dword 0
    call eax
    add esp, 4
    mov dword [_guest_timer_active], 0
.done:
    mov eax, [_mouse_delivery]
    test eax, eax
    jz .nomouse
    mov dword [_mouse_delivery], 0
    mov ebx, [_mouse_delivery + 4]
    mov ecx, [_mouse_delivery + 8]
    mov edx, [_mouse_delivery + 12]
    inc dword [_guest_calls]
    call _guest_mouse_handler
.nomouse:
    popad
.skip:
    popfd
    ret

ja_int386_dispatch:
    push dword [_ja_int386_vector]
    call x86_int
    ret

section .data data align=4
host_stack: dd 0
_ja_int386_vector: dd 0
global _ja_checks_off
_ja_checks_off: dd 0
