#!/bin/bash
# Regenerates the x64 listing from JA.EXE with the x64 profile and assembles it (stage 1 experiment).
set -e
S="<scratch>/stage1"
NASM="D:/Projects/GIT/Other/JaggedAlliance/.claude/worktrees/jagged-alliance-portable-conversion-51e586/third_party/nasm/nasm.exe"
cd "$S/x64/build"
cp ../profile/*.sci .
"$S/sr-x64/SR.exe" "${JA_EXE:-D:/Games/Jagged Alliance/JA.EXE}" ja.asm > translate.log 2>&1 || { tail translate.log; exit 1; }
if grep -q "UNSUPPORTED\|Error" translate.log; then grep "UNSUPPORTED\|Error" translate.log; exit 1; fi
sed -i -E 's/^(\s*j[a-z]+) short /\1 /I' seg01.inc
[ -x ../patch-listing.sh ] && ../patch-listing.sh
cat >> ja.asm <<'EOT'
global guest_keys
guest_keys equ loc_9B64A
global guest_key_read
guest_key_read equ loc_9B69C
global guest_key_write
guest_key_write equ loc_9B69D
global guest_key_count
guest_key_count equ loc_9B69E
global guest_intro_skip
guest_intro_skip equ loc_95DC4
global guest_mouse_event
guest_mouse_event equ loc_337CA0
global guest_mouse_left
guest_mouse_left equ loc_337CA4
global guest_mouse_x
guest_mouse_x equ loc_337CB0
global guest_mouse_y
guest_mouse_y equ loc_337CB4
global guest_tile_code
guest_tile_code equ loc_A8C48
global guest_sprintf
guest_sprintf equ loc_75668
global guest_remap_rect
guest_remap_rect equ loc_52481
EOT
"$NASM" -O1 -f win64 -w-number-overflow -w-prefix-seg -I ../x64-support/ -I ../profile/ -o ja.obj ja.asm > assemble.log 2>&1 || { grep error assemble.log | head -20; exit 1; }
ls -la ja.obj
