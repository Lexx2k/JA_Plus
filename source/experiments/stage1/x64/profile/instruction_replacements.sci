loc_75C01,2,jecxz loc_75C0E
loc_75C09,2,jnz loc_75C0E
loc_75C0C,4,db 0x66, 0xA9|loc_75C0E:|db 0x89, 0xCF
loc_75C36,2,jecxz loc_75C43
loc_75C3E,2,jnz loc_75C43
loc_75C41,4,db 0x66, 0xA9|loc_75C43:|db 0x89, 0xCF
loc_68084,6,nop
loc_6817C,2,RET
loc_775CC,1,jmp win_register_timer
loc_777AA,1,jmp win_set_timer_period
loc_77820,1,jmp win_set_timer_frequency
loc_779EA,1,jmp win_start_timer
loc_77B88,1,jmp win_release_timer
loc_76CDF,1,jmp win_audio_shutdown
loc_77F8D,1,jmp win_install_digital
loc_79ABD,1,jmp win_install_midi
loc_780E7,1,jmp win_alloc_sample
loc_78338,1,jmp win_init_sample
loc_784AB,1,jmp win_sample_address
loc_7852D,1,jmp win_sample_type
loc_785AF,1,jmp win_start_sample
loc_786F6,1,jmp win_end_sample
loc_78763,1,jmp win_sample_rate
loc_787D9,1,jmp win_sample_volume
loc_788C5,1,jmp win_sample_loops
loc_7893B,1,jmp win_sample_status
loc_79101,1,jmp win_sample_ready
loc_791E6,1,jmp win_sample_load
loc_78DB4,1,jmp win_digital_volume
loc_7A524,1,jmp win_midi_volume
loc_79C17,1,jmp win_alloc_sequence
loc_79D69,1,jmp win_init_sequence
loc_79E62,1,jmp win_start_sequence
loc_79FA9,1,jmp win_end_sequence
loc_7A098,1,jmp win_sequence_volume
loc_7A190,1,jmp win_sequence_status
loc_7AE9F,1,jmp win_sequence_position
loc_7646D,2,fpatan
loc_7D690,8,mov word [loc_9BC56], 0x003b ; smsw: protected mode, coprocessor present
loc_7D6A3,4,mov dword [r11d], 0|mov dword [r11d+4], 0 ; sidt [esp]
loc_7E7E8,3,nop ; lsl eax, eax with eax = 0
loc_7E9F8,3,nop ; lsl eax, eax with eax = 0
loc_85D4A,3,mov [ja_int386_vector], esi|xor esi, esi ; int386: remember the interrupt number and always use table entry 0 (the original indexes a table of "int n / ret" stubs)
loc_85DF0,3,jmp ja_int386_dispatch ; int386 table entry 0: host stub that raises interrupt [ja_int386_vector] and returns
loc_395B5,4,xchg ah, al|add al, [r11d+0x4]|xchg ah, al ; add ah, [esp+0x4]: AH cannot be combined with r11
loc_3F426,4,xchg bh, bl|add [r11d+0x54], bl|xchg bh, bl ; add [esp+0x54], bh: BH cannot be combined with r11
loc_528A0,6,ja_pal1:|PUSH32 eax|mov al, [esi]|CALL x86_out_dx_al|mov al, [esi+1]|CALL x86_out_dx_al|mov al, [esi+2]|CALL x86_out_dx_al|POP32 eax|lea esi, [esi+4]|dec ecx|jnz ja_pal1 ; outsb x3, inc esi, loopnz (palette upload)
loc_52A56,6,ja_pal2:|PUSH32 eax|mov al, [esi]|CALL x86_out_dx_al|mov al, [esi+1]|CALL x86_out_dx_al|mov al, [esi+2]|CALL x86_out_dx_al|POP32 eax|lea esi, [esi+4]|dec ecx|jnz ja_pal2 ; outsb x3, inc esi, loopnz (palette upload)
loc_7F3B9,2,jecxz ja_retrace_done ; x64 backend has no jecxz
loc_52DD8,2,call rsi ; tile program (x86 machine code loaded from TILESn.DAT: mov [edi+x], imm / add edi, ebx / ret): run it with a native call so that its "ret" works in 64-bit mode
