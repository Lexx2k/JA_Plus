loc_88134,0x8,0x0 ; jae+jne pair: SR adds ZF itself (SR_disassemble_change_cjump_iflags); our CF entries must include it
loc_88136,0x0,0x8
loc_27BF2,0x0,0x8 ; setnz after the replaced test cl, bh (loc_27BF0) reads ZF from eflags
