# Show the original F9 personal sight count on the native tactical portraits (host part: the
# HookPsight* functions in host-portrait-overlay.c, which also describe it). Every place is a
# HOST_HOOK line; the label's y is kept by a changed operand.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$ErrorActionPreference = 'Stop'
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")

function Swap([string]$before, [string]$after) {
    if ([regex]::Matches($script:source, [regex]::Escape($before)).Count -ne 1) {
        throw "Portrait sight patch expected one match for $before"
    }
    $script:source = $script:source.Replace($before, $after)
}

# Preserve the original portrait y coordinate while drawing the assignment label.
Swap "mov edx, [loc_93E60]`nadd edi, 0xc`npush 0x1`nshl eax, 0x3`npush edi" `
     "mov edx, [loc_93E60]`nlea ecx, [edi+0xc]`npush 0x1`nshl eax, 0x3`npush ecx"
# the count on a side portrait (back buffer) and on a portrait of the wide view (map picture)
Swap "loc_32082:`ncmp byte [esp+0x14], 0x0" "loc_32082:`nHOST_HOOK HookPsightPanel`ncmp byte [esp+0x14], 0x0"
Swap "loc_32359:`npush dword 0xff" "loc_32359:`nHOST_HOOK HookPsightWide`npush dword 0xff"
# side portraits whose count changed are drawn again
Swap "loc_176C8:`ncall zoom_menu" "loc_176C8:`ncall zoom_menu`nHOST_HOOK HookPsightRefresh"
Swap "loc_23B4C:`npush esi" "loc_23B4C:`nHOST_HOOK HookPsightRefresh`npush esi"
# a click on a count: CF = 1 handled
Swap "loc_14201:`nmov ecx, [loc_229CDC]" `
     "loc_14201:`nHOST_HOOK HookPsightClick`njc near loc_1479A`nmov ecx, [loc_229CDC]"

$head = "extern _HookPsightPanel`nextern _HookPsightWide`nextern _HookPsightRefresh`nextern _HookPsightClick`n`n"
[IO.File]::WriteAllText($Path, $head + $source, [Text.Encoding]::ASCII)
