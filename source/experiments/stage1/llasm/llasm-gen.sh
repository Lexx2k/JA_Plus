#!/bin/bash
# Stage 1: generates the llasm listing of JA.EXE with the llasm profile (llasm-profile/) into llasm-gen/.
# usage: llasm-gen.sh [diag]   diag = SR build that reports every failing region instead of stopping at the first
S="<scratch>/stage1"
SR="$S/sr-llasm/SR.exe"; [ "$1" = diag ] && SR="$S/sr-llasm-diag/SR.exe"
G="${LLASM_GEN:-$S/llasm-gen}"; rm -rf "$G"; mkdir -p "$G"; cd "$G"
cp "${LLASM_PROFILE:-$S/llasm-profile}"/*.sci .
"$SR" "${JA_EXE:-D:/Games/Jagged Alliance/JA.EXE}" ja.llasm > translate.log 2>&1; rc=$?
echo "SR exit $rc; errors: $(grep -c '^Error' translate.log), warnings: $(grep -c '^Warning' translate.log)"
