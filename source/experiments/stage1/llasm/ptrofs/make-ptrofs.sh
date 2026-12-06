#!/bin/bash
# Stage 1, ptrofs: llasm build of the game with guest addresses as offsets from cpu->_pointer_offset.
# Same input as llasm-run/make-run.sh (SR llasm listing + text fixes + ja-host.llinc), converted with
# llasm.js -m64 -inline-idiv -pic -ptrofs (SR's SConstruct flags for ptrofs builds), then clang -O2.
# usage: make-ptrofs.sh [regen]   regen = run SR and the text fixes again (else reuse llasm-run/build/in)
set -e
S="<scratch>/stage1"
W="D:/Projects/GIT/Other/JaggedAlliance/.claude/worktrees/jagged-alliance-portable-conversion-51e586"
P="$S/ptrofs"; B="$P/build"; mkdir -p "$B/in"
if [ "$1" = regen ]; then
  bash "$S/llasm-gen.sh" | tail -1
  cp "$S"/llasm-gen/*.llinc "$S/llasm-inc/macros.llinc" "$S/llasm-run/ja-host.llinc" "$B/in/"
  grep -Ev '^proc (win_.*|ja_int386_proc) external$' "$S/llasm-inc/extern.llinc" > "$B/in/extern.llinc"
  sed -i 's/^daddr (loc_93E80 + (2))$/daddr loc_93E80/' "$B/in/seg01_data.llinc"
  for l in loc_9B64A loc_9B69C loc_9B69D loc_9B69E loc_95DC4 loc_A8C48 loc_22A039 loc_222C12; do
    sed -i "s/^dlabel $l\$/dlabel $l global/" "$B/in/seg02_data.llinc"; done
  { grep '^include \(llasm\|extern\|macros\)' "$S/llasm-gen/ja.llasm"; grep '^define ' "$S/llasm-gen/ja.llasm"
    grep -v '^define \|^include \(llasm\|extern\|macros\)' "$S/llasm-gen/ja.llasm"; echo "include ja-host.llinc"; } > "$B/in/ja.llasm"
else
  cp "$S"/llasm-run/build/in/* "$B/in/"
fi
cd "$B"
node --max-old-space-size=8192 "$S/llasm-port/llasm.js" -m64 -inline-idiv -pic -ptrofs -I in -I "$W/third_party/SR/SR/llasm-support" in/ja.llasm -o ja.ll
clang -Wno-override-module --target=x86_64-pc-windows-msvc -O2 -c ja.ll -o ja-ptrofs.obj
ls -la ja-ptrofs.obj
