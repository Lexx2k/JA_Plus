; Hooks: one line in the listing calls patch logic written in C (source\host\host-hook.h).
;     HOST_HOOK HookName        ; C: void HookName(HookRegs *r)
; The patch also declares "extern _HookName". Every register and flag is kept unless the C
; function changes it; the thunk (host_hook_thunk in source\host\startup.asm) runs the C function
; on a stack of its own.
extern host_hook_thunk

%macro HOST_HOOK 1
    push dword _%1
    call host_hook_thunk
%endmacro
