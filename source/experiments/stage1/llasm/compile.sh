#!/bin/bash
# usage: compile.sh <in.ll> <triple> <out.o> [opt]   -- compiles llasm.js output with clang, logs time
in="$1"; t="$2"; o="$3"; opt="${4:--O2}"
s=$(date +%s)
clang -Wno-override-module --target="$t" $opt -c "$in" -o "$o" > "$o.log" 2>&1; rc=$?
e=$(date +%s)
echo "$in -> $o target $t $opt rc=$rc $((e-s)) s $(stat -c %s "$o" 2>/dev/null) bytes" | tee -a "$o.log"
