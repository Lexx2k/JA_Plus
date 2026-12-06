# Clip the 91 x 11 office tooltip before saving, restoring, or drawing it. The clamp (left and top
# stay inside the 320 x 200 frame) is HookOfficeClip (host-mods-window.c, source\host\host-hook.h),
# called with edx = left, ebx = top at the 13 sites that copy the background and at the text draw.
$path = Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'
$source = [IO.File]::ReadAllText($path).Replace("`r`n", "`n")
$start = $source.IndexOf("loc_4EDED:`n")
$end = $source.IndexOf("loc_4F548:`n")
if ($start -lt 0 -or $end -le $start -or $source.Contains('HOST_HOOK HookOfficeClip')) {
    throw 'Expected original office tooltip routines missing.'
}
$office = $source.Substring($start, $end - $start)
$rectangles = 'sub ebx, 0xa(?=
(?:mov [^
]+
)?ACTION_CALL
call loc_(?:467E4|468B0)
)'
if ([regex]::Matches($office, $rectangles).Count -ne 13) {
    throw 'Unexpected office tooltip background copy sites.'
}
$office = [regex]::Replace($office, $rectangles, "sub ebx, 0xa`nHOST_HOOK HookOfficeClip")
$textOriginal = @"
mov ecx, esi
mov eax, [loc_229D04]
push 0x0
sub eax, 0xa
mov ebx, 0x140
push eax
mov edx, [loc_95678]
"@
$textClipped = @"
mov edx, esi
mov ebx, [loc_229D04]
push 0x0
sub ebx, 0xa
HOST_HOOK HookOfficeClip
mov ecx, edx
push ebx
mov ebx, 0x140
mov edx, [loc_95678]
"@
$textOriginal = $textOriginal.Replace("`r`n", "`n")
if ([regex]::Matches($office, [regex]::Escape($textOriginal)).Count -ne 1) {
    throw 'Unexpected office tooltip draw site.'
}
$office = $office.Replace($textOriginal, $textClipped.Replace("`r`n", "`n"))
$source = "extern _HookOfficeClip`n" + $source.Substring(0, $start) + $office + $source.Substring($end)
[IO.File]::WriteAllText($path, $source, [Text.Encoding]::ASCII)
