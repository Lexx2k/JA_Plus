#!/bin/bash
# Stage 1 ptrofs: runs the -m64 llasm build (llasm-run/build/jall.exe) and the -ptrofs build (ptrofs/build/jall-ptrofs.exe)
# through the same probe sequences (hidden, muted, run-host.sh) and compares the captures byte-wise.
# ptrofs variants: default window (image 16 MB above guest 0), JA_PTROFS_GAP_MB=2100 (image at guest 0x83400000,
# guest addresses above 2 GB), JA_PTROFS_BLOCK_LOW4G=1 (everything free below 4 GB reserved, as __PAGEZERO on macOS arm64).
S="<scratch>/stage1"
M64="$S/llasm-run/build/jall.exe"; PTR="$S/ptrofs/build/jall-ptrofs.exe"; SAVE="$S/fix/save-combat-1"
ev() { mapfile -t E < <(tr -d '\r' < "$S/runs/fix-llasm-$1/events.txt"); }   # the sequences of the -m64 save-load fix runs
run() { local exe="$1" tag="$2" seq="$3" secs="$4"; shift 4; ev "$seq"
  env "$@" JA_PRELOAD="$([ "$seq" = tactical ] && echo "$SAVE")" bash "$S/run-host.sh" "$exe" "$tag" "$secs" "${E[@]}" | head -1 | sed "s/^/$tag: /"
  grep -h "^ptrofs:" "$S/runs/$tag/stderr.log" | sed "s/^/  /"; tail -1 "$S/runs/$tag/stderr.log" | sed "s/^/  /"; }
cmpcaps() { local a="$1" b="$2"; for r in "$S/runs/$b"/cap-*.bmp; do n=$(basename "$r"); f="$S/runs/$a/$n"   # every reference capture
  if [ ! -f "$f" ]; then echo "  $a/$n MISSING"
  elif cmp -s "$f" "$r"; then echo "  $a/$n == $b/$n (byte-identical)"
  else echo "  $a/$n != $b/$n: $(node "$S/ptrofs/pixdiff.js" "$f" "$S/runs/$b/$n")"; fi; done; }
for seq in menu newgame tactical; do
  secs=$([ $seq = menu ] && echo 40 || echo 60)
  run "$M64" chk-m64-$seq $seq $secs
  run "$PTR" chk-ptrofs-$seq $seq $secs
  run "$PTR" chk-ptrofs-$seq-gap2100 $seq $secs JA_PTROFS_GAP_MB=2100
  run "$PTR" chk-ptrofs-$seq-block4g $seq $secs JA_PTROFS_BLOCK_LOW4G=1
  for v in chk-ptrofs-$seq chk-ptrofs-$seq-gap2100 chk-ptrofs-$seq-block4g; do cmpcaps $v chk-m64-$seq; done
  cmpcaps chk-m64-$seq fix-llasm-$seq
done
