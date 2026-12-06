#!/bin/bash
# usage: run-host.sh <exe> <tag> <seconds> <event lines...>   (events: "<ms> key <vk> 0", "<ms> capture <n> 0", "<ms> close 0 0")
S="<scratch>/stage1"
exe="$1"; tag="$2"; secs="$3"; shift 3
R="$S/runs/$tag"; rm -rf "$R"; mkdir -p "$R/overlay"; [ -n "$JA_PRELOAD" ] && cp -r "$JA_PRELOAD"/. "$R/overlay/"
printf '%s\n' "$@" > "$R/events.txt"
export JA_MUTE=1 JA_HIDE_DISPLAY=1
export JA_CD_ROOT='D:\Projects\GIT\Other\JaggedAlliance\temp\sr-probe\windows-host\disc'
export JA_SOUND_CFG="${JA_SOUND_CFG:-D:\Projects\GIT\Other\JaggedAlliance\temp\sr-probe\windows-host\sound-none.cfg}"
export JA_MENU_ART_DIR='D:\Projects\GIT\Other\JaggedAlliance\.claude\worktrees\jagged-alliance-portable-conversion-51e586\game\data\menu'
export JA_WRITE_ROOT="$(cygpath -w "$R/overlay")"
export JA_PROBE_EVENTS="$(cygpath -w "$R/events.txt")"
export JA_CAPTURE_PREFIX="$(cygpath -w "$R/cap")"
cd "/d/Games/Jagged Alliance"
start=$(date +%s.%N)
timeout "$secs" "$exe" > "$R/stdout.log" 2> "$R/stderr.log"; rc=$?
end=$(date +%s.%N)
echo "exit $rc after $(node -e "console.log(($end-$start).toFixed(2))") s"
cd "$R"; for f in cap-*.bmp; do [ -f "$f" ] && ffmpeg -loglevel error -y -i "$f" "${f%.bmp}.png"; done; ls "$R"
