#!/bin/bash
# Stage 1: llasm build of the unpatched game for x86-64 Windows, linked with host64.c through glue.c.
# Steps: SR llasm listing (llasm-gen.sh) -> text fixes -> llasm.js -m64 -> clang -O2 -> cl/link (build-run.cmd).
set -e
S="<scratch>/stage1"
W="D:/Projects/GIT/Other/JaggedAlliance/.claude/worktrees/jagged-alliance-portable-conversion-51e586"
R="$S/llasm-run"; B="$R/build"; mkdir -p "$B/in"
bash "$S/llasm-gen.sh" | tail -1
cp "$S"/llasm-gen/*.llinc "$S/llasm-inc/macros.llinc" "$R/ja-host.llinc" "$B/in/"
grep -Ev '^proc (win_.*|ja_int386_proc) external$' "$S/llasm-inc/extern.llinc" > "$B/in/extern.llinc"      # defined in ja-host.llinc
sed -i 's/^daddr (loc_93E80 + (2))$/daddr loc_93E80/' "$B/in/seg01_data.llinc"
for l in loc_9B64A loc_9B69C loc_9B69D loc_9B69E loc_95DC4 loc_A8C48 loc_22A039 loc_222C12; do   # data the host reads
  sed -i "s/^dlabel $l\$/dlabel $l global/" "$B/in/seg02_data.llinc"; done
{ grep '^include \(llasm\|extern\|macros\)' "$S/llasm-gen/ja.llasm"; grep '^define ' "$S/llasm-gen/ja.llasm"
  grep -v '^define \|^include \(llasm\|extern\|macros\)' "$S/llasm-gen/ja.llasm"; echo "include ja-host.llinc"; } > "$B/in/ja.llasm"
cd "$B"
node --max-old-space-size=8192 "$S/llasm-port/llasm.js" -m64 -inline-idiv -I in -I "$W/third_party/SR/SR/llasm-support" in/ja.llasm -o ja.ll
clang -Wno-override-module --target=x86_64-pc-windows-msvc -O2 -c ja.ll -o ja-llasm.obj
ls -la ja-llasm.obj
