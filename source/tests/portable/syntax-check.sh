#!/bin/sh
# Checks that the feature modules are portable C: each one is compiled (syntax only) as for a
# POSIX system, with every Windows name and Windows C library spelling made an error.
#   sh source/tests/portable/syntax-check.sh [compiler]     (default gcc; MinGW gcc works on Windows)
# host-sys.c and host-png.c are checked in both of their forms.
cc=${1:-gcc}
root=$(cd "$(dirname "$0")/../../.." && pwd)
host="$root/source/host"
work=${TMPDIR:-/tmp}/ja-syntax-check.$$
mkdir -p "$work"
trap 'rm -rf "$work"' EXIT
modules="host-mods.c host-mods-ai.c host-mods-crouch.c host-mods-data.c host-mods-faces.c host-mods-micky.c host-campaign-save.c
 host-mods-options.c host-mods-pictures.c host-mods-quirks.c host-mods-realtime.c host-mods-relvoices.c
 host-mods-autobandage.c host-mods-autoaim.c host-mods-sector-stash.c host-mods-saves.c host-mods-speech.c host-mods-voices.c host-mods-weapons.c host-maps.c host-png.c
 host-tactical-mouth.c host-detailed-portraits.c host-portrait-overlay.c"
failed=0
for m in $modules; do
  # The standard headers first, then the poison, then the module: a module that includes
  # <windows.h> or calls a Windows function no longer compiles.
  cat > "$work/check.c" <<EOF
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "host-sys.h"
#undef _countof
#undef _TRUNCATE
#pragma GCC poison DWORD HANDLE BOOL WORD BYTE UINT LONG HRESULT MAX_PATH TRUE FALSE
#pragma GCC poison CreateFileA ReadFile WriteFile CloseHandle GetFileSizeEx GetFileAttributesA GetFileAttributesExA
#pragma GCC poison CreateDirectoryA DeleteFileA CopyFileA MoveFileExA FindFirstFileA FindNextFileA FindClose
#pragma GCC poison GetModuleFileNameA GetEnvironmentVariableA GetTickCount GetLocalTime CompareFileTime
#pragma GCC poison CoInitializeEx CoUninitialize CoCreateInstance MultiByteToWideChar
#pragma GCC poison _snprintf_s fopen_s strcpy_s strncpy_s strncat_s sscanf_s _stricmp _strnicmp _strdup _countof _TRUNCATE
#include "$m"
EOF
  if ! "$cc" -std=c11 -fsyntax-only -Wall -Wno-unknown-pragmas -Wno-pointer-to-int-cast -DHOST_SYS_FORCE_POSIX -I"$host" "$work/check.c"; then
    echo "NOT PORTABLE: $m"
    failed=1
  fi
done
for f in host-sys.c host-png.c host-hook.c; do
  "$cc" -std=c11 -fsyntax-only -Wall -Wextra -I"$host" "$host/$f" || failed=1
  "$cc" -std=c11 -fsyntax-only -Wall -Wextra -DHOST_SYS_FORCE_POSIX -I"$host" "$host/$f" || failed=1
done
[ $failed = 0 ] && echo "all modules compile as portable C"
exit $failed
