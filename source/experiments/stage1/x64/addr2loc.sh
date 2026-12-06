#!/bin/bash
# usage: addr2loc.sh <absolute hex address in cseg01> [context lines]  -> listing lines around it (needs build/ja.lst)
S="<scratch>/stage1"
cd "$S/x64/build"
line=$(grep " guest_entry" ja64.map | head -1)
secoff=$(echo "$line" | awk '{print $1}' | cut -d: -f2); abs=$(echo "$line" | awk '{print $3}')
base=$(( 0x$abs - 0x$secoff ))
off=$(printf "%08X" $(( 0x$1 - base )))
n=$(grep -n -m1 "^ *[0-9]* $off " ja.lst | cut -d: -f1)
[ -z "$n" ] && { echo "offset $off not found"; exit 1; }
c=${2:-25}
sed -n "$((n-c)),$((n+6))p" ja.lst | cut -c1-140
