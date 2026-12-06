#!/bin/bash
# Stage 1: 32-bit twin (unpatched game + the same minimal host) for the speed comparison.
set -e
S="<scratch>/stage1"
W="D:/Projects/GIT/Other/JaggedAlliance/.claude/worktrees/jagged-alliance-portable-conversion-51e586"
cd "$S/x86/build"
cp ../profile/*.sci .
"$W/out/sr/SR.exe" "${JA_EXE:-D:/Games/Jagged Alliance/JA.EXE}" ja.asm > translate.log 2>&1 || { tail translate.log; exit 1; }
sed -i -E 's/^(\s*j[a-z]+) short /\1 /I' seg01.inc
cat >> ja.asm <<'EOT'
global _guest_keys
_guest_keys equ loc_9B64A
global _guest_key_read
_guest_key_read equ loc_9B69C
global _guest_key_write
_guest_key_write equ loc_9B69D
global _guest_key_count
_guest_key_count equ loc_9B69E
global _guest_intro_skip
_guest_intro_skip equ loc_95DC4
global _guest_tile_code
_guest_tile_code equ loc_A8C48
global _guest_sprintf
_guest_sprintf equ loc_75668
global _guest_remap_rect
_guest_remap_rect equ loc_52481
global _guest_current_sector
_guest_current_sector equ loc_22A039
global _guest_sector_quest_items
_guest_sector_quest_items equ loc_222C12
EOT
"$W/third_party/nasm/nasm.exe" -O1 -f win32 -I "$W/third_party/SR/SR/x86-support/" -I ../profile/ -o ja.obj ja.asm > assemble.log 2>&1 || { grep error assemble.log | head; exit 1; }
ls -la ja.obj
