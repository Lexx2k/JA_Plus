;;
;;  Copyright (C) 2016 Roman Pauer
;;
;;  Permission is hereby granted, free of charge, to any person obtaining a copy of
;;  this software and associated documentation files (the "Software"), to deal in
;;  the Software without restriction, including without limitation the rights to
;;  use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
;;  of the Software, and to permit persons to whom the Software is furnished to do
;;  so, subject to the following conditions:
;;
;;  The above copyright notice and this permission notice shall be included in all
;;  copies or substantial portions of the Software.
;;
;;  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
;;  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
;;  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
;;  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
;;  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
;;  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
;;  SOFTWARE.
;;

%macro ACTION_UNCONDITIONAL_SHORT_JUMP_BACKWARD 0
    ; no check (benchmark variant)
%endmacro

%macro ACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD 0
    ; do nothing
%endmacro

%macro ACTION_UNCONDITIONAL_JUMP 0
    ; no check (benchmark variant)
%endmacro

%macro ACTION_LOOP_BACKWARD 0
    ; no check (benchmark variant)
%endmacro

%macro ACTION_LOOP_FORWARD 0
    ; do nothing
%endmacro

%macro ACTION_CONDITIONAL_JUMP_BACKWARD 0
    ; no check (benchmark variant)
%endmacro

%macro ACTION_CONDITIONAL_JUMP_FORWARD 0
    ; do nothing
%endmacro

%macro ACTION_CALL 0
    ; no check (benchmark variant)
%endmacro


; Portable patch hook: calls a C function "void name(Registers *r)" with all guest registers and
; the flags saved on the guest stack (the C function may change them). Nothing else is disturbed.
%macro HOST_HOOK 1
extern %1
extern ja_host_hook
    mov r10d, %1
    call ja_host_hook
%endmacro
