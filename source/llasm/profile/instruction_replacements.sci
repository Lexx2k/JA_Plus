loc_75C01,2,;jecxz loc_75C0E|ctcallz ecx, loc_75C0E|tcall loc_75C03|endp|proc loc_75C03 ; jump into the middle of "test ax, imm16" (see src\listing): split the overlapping instructions
loc_75C09,2,;jnz loc_75C0E|and tmp1, eflags, ZF|ctcallz tmp1, loc_75C0E|tcall loc_75C0B|endp|proc loc_75C0B ; ZF comes from x86_repne_scasb
loc_75C0C,4,;test ax, 0xcf89 (flags not used afterwards)|tcall loc_75C10|endp|proc loc_75C0E|;mov edi, ecx|mov edi, ecx|tcall loc_75C10|endp|proc loc_75C10
loc_75C36,2,;jecxz loc_75C43|ctcallz ecx, loc_75C43|tcall loc_75C38|endp|proc loc_75C38 ; same as loc_75C01
loc_75C3E,2,;jnz loc_75C43|and tmp1, eflags, ZF|ctcallz tmp1, loc_75C43|tcall loc_75C40|endp|proc loc_75C40
loc_75C41,4,;test ax, 0xcf89 (flags not used afterwards)|tcall loc_75C45|endp|proc loc_75C43|;mov edi, ecx|mov edi, ecx|tcall loc_75C45|endp|proc loc_75C45
loc_68084,6,;nop (6 bytes; mouse handler entry, as in src\listing)
loc_6817C,2,;pop ds + retf replaced by ret (as in the x86 profile; the code after it becomes dead)|POP tmp1|tcall tmp1|endp|proc loc_6817E_dead
loc_27BF0,2,;test cl, bh|lshr tmp1, ebx, 8|and tmp1, tmp1, ecx|and tmpcnd, tmp1, 0xff|and eflags, eflags, 0xfffff73e|cmovz tmpcnd, tmp2, ZF, 0|or eflags, eflags, tmp2|and tmp2, tmpcnd, SF|or eflags, eflags, tmp2 ; llasm backend cannot combine cl with bh (cmovz: condition first, then destination)
loc_4667E,2,;mul dl|and tmp1, eax, 0xff|and tmp2, edx, 0xff|mul tmp1, tmp1, tmp2|and eax, eax, 0xffff0000|or eax, eax, tmp1 ; 8-bit mul not supported by the llasm backend (CF/OF unused here)
loc_65AF5,2,;mul dl|and tmp1, eax, 0xff|and tmp2, edx, 0xff|mul tmp1, tmp1, tmp2|and eax, eax, 0xffff0000|or eax, eax, tmp1 ; same (flags overwritten by the following cmp)
loc_5352A,2,;test eax, eax (result unused: the following add esp sets the flags)|tcall loc_5352C|endp
loc_756C6,5,;fldcw word [esp]|load16z tmp1, esp, 1|FLDCW_UINT16 tmp1|;frndint|call ja_x87_frndint_void $ ; frndint is not in SR's x87 support: game-specific C helper
loc_7646B,4,;fxch st1|FXCH_ST 1|;fpatan|call ja_x87_fpatan_void $ ; fpatan is not in SR's x87 support: game-specific C helper
loc_7D6A0,7,;sub esp, 8|sub esp, esp, 8|;sidt [esp] (no interrupt descriptor table in a host: store zeros, as the x64 build does)|store 0, esp, 1|add tmpadr, esp, 4|store16 0, tmpadr, 1
loc_7E7E6,5,;mov eax, ds|;lsl eax, eax|mov eax, 0 ; as in the x64 build: eax = 0
loc_7E9F6,5,;mov eax, ds|;lsl eax, eax|mov eax, 0 ; as in the x64 build: eax = 0
loc_7D7B0,6,;and ecx, -3|and ecx, ecx, 0xfffffffd|;mov cr0, ecx (Watcom FPU emulator switch, never reached in a protected-mode host)|tcall loc_7D7B6|endp
loc_7D885,6,;or cx, dx|or tmp1, ecx, edx|and tmp1, tmp1, 0xffff|and ecx, ecx, 0xffff0000|or ecx, ecx, tmp1|;mov cr0, ecx (never reached)|tcall loc_7D88B|endp
loc_893D9,5,;mov dl, 0x1|and edx, edx, 0xffffff00|or edx, edx, 1|;mov cr0, eax (never reached)
loc_8943E,5,;and al, 0xfb|and eax, eax, 0xfffffffb|;mov cr0, eax (never reached)
loc_528A0,6,;outsb x3, inc esi, loopnz (palette upload; outsb is not in the llasm backend; the timer checkpoint of the x86 listing's loop kept)|mov tmp2, eax|load8z tmp1, esi, 1|and eax, eax, 0xffffff00|or eax, eax, tmp1|OUT_DX_al|add tmpadr, esi, 1|load8z tmp1, tmpadr, 1|and eax, eax, 0xffffff00|or eax, eax, tmp1|OUT_DX_al|add tmpadr, esi, 2|load8z tmp1, tmpadr, 1|and eax, eax, 0xffffff00|or eax, eax, tmp1|OUT_DX_al|mov eax, tmp2|add esi, esi, 4|ACTION_LOOP_BACKWARD|sub ecx, ecx, 1|ctcallnz ecx, loc_528A0|tcall loc_528A6|endp|proc loc_528A6
loc_52A56,6,;outsb x3, inc esi, loopnz (palette upload)|mov tmp2, eax|load8z tmp1, esi, 1|and eax, eax, 0xffffff00|or eax, eax, tmp1|OUT_DX_al|add tmpadr, esi, 1|load8z tmp1, tmpadr, 1|and eax, eax, 0xffffff00|or eax, eax, tmp1|OUT_DX_al|add tmpadr, esi, 2|load8z tmp1, tmpadr, 1|and eax, eax, 0xffffff00|or eax, eax, tmp1|OUT_DX_al|mov eax, tmp2|add esi, esi, 4|ACTION_LOOP_BACKWARD|sub ecx, ecx, 1|ctcallnz ecx, loc_52A56|tcall loc_52A5C|endp|proc loc_52A5C
loc_7F3B9,2,;jecxz loc_7F3CD|ctcallz ecx, loc_7F3CD|tcall loc_7F3BB|endp ; no jecxz in the llasm backend
loc_7D689,15,;mov byte [loc_9BC58], 0x1|store8 1, loc_9BC58, 1|;smsw word [loc_9BC56] (protected mode, coprocessor present, as in the x64 build)|store16 0x3b, loc_9BC56, 1
loc_7D7AA,3,;mov ecx, cr0 (never reached)|mov ecx, 0x11
loc_7D878,3,;mov ecx, cr0 (never reached)|mov ecx, 0x11
loc_893D4,3,;mov eax, cr0 (never reached)|mov eax, 0x11
loc_8943B,3,;mov eax, cr0 (never reached)|mov eax, 0x11
loc_5B218,2,;mov es, eax (segment register, ignored)|tcall loc_5B21A|endp ; SR leaves a region holding only an ignored segment move unterminated
loc_7D434,2,;mov es, eax (segment register, ignored)|tcall loc_7D436|endp ; same
loc_85D4A,10,;lea esi, [esi+2*esi] / lea eax, [esi+loc_85DF0]: int386 "returns" into a table of "int n / ret" stubs at a computed code address; remember the number and use a host procedure instead (as the x64 profile does)|store esi, ja_int386_vector, 4|mov eax, ja_int386_proc
loc_52DD8,2,;call esi (tile program: x86 code from DAT\TILESn.DAT, run by the C interpreter ja_tile_program in glue.c instead of natively)|call ja_tile_program $
