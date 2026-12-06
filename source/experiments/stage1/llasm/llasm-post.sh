#!/bin/bash
# Stage 1: prepares SR's llasm listing (llasm-gen/) for llasm.js in llasm-build/in/ and converts it.
# usage: llasm-post.sh <name> [llasm.js options...]   e.g. llasm-post.sh ja-m64 -m64 -inline-idiv
S="<scratch>/stage1"
W="D:/Projects/GIT/Other/JaggedAlliance/.claude/worktrees/jagged-alliance-portable-conversion-51e586"
B="${LLASM_BUILD:-$S/llasm-build}"; G="${LLASM_GEN:-$S/llasm-gen}"; I="${LLASM_INC:-$S/llasm-inc}"; name="$1"; shift
mkdir -p "$B/in" "$B/out"
cp "$G"/*.llinc "$I"/*.llinc "$B/in/"
# 1. llasm's daddr takes a plain name: the one "daddr (loc_93E80 + (2))" lies in the code bytes after the
#    jump table loc_5E4FC that SR copied into the constant code image; nothing reads it as data.
sed -i 's/^daddr (loc_93E80 + (2))$/daddr loc_93E80 ; stage1: was (loc_93E80 + (2)); not read as data/' "$B/in/seg01_data.llinc"
grep -q '^daddr (' "$B"/in/*.llinc && { echo "unexpected daddr with offset:"; grep -n '^daddr (' "$B"/in/*.llinc; exit 1; }
# 2. llasm resolves "define" while reading, so the defines (global aliases) must come before the data segments.
{ grep '^include \(llasm\|extern\|macros\)' "$G/ja.llasm"; grep '^define ' "$G/ja.llasm"
  grep -v '^define \|^include \(llasm\|extern\|macros\)' "$G/ja.llasm"; } > "$B/in/ja.llasm"
cd "$B"
node --max-old-space-size=8192 "$S/llasm-port/llasm.js" "$@" -I in -I "$W/third_party/SR/SR/llasm-support" in/ja.llasm -o "out/$name.ll" > "out/$name.log" 2>&1
rc=$?; echo "llasm.js exit $rc, $(grep -c . "out/$name.log") log lines, $(stat -c %s "out/$name.ll" 2>/dev/null) bytes"
