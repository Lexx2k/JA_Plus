# Main menu lifecycle (host-menu.c): skip the startup intro on request and release loose art on exit.
$path = Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'
$source = [IO.File]::ReadAllText($path).Replace("`r`n", "`n")
$anchors = @(
    @("mov [loc_337964], ebx`ntest dl, dl`nACTION_CONDITIONAL_JUMP_FORWARD`njz near loc_66717`n", "mov [loc_337964], ebx`ntest dl, dl`nACTION_CONDITIONAL_JUMP_FORWARD`njz near loc_66717`nHOST_HOOK HookMenuSkipIntros`njnz near loc_66AED`n"),
    @("mov edx, loc_90ED4`nmov eax, loc_90EC4`nACTION_CALL`ncall loc_5D0C8", "HOST_HOOK HookMenuClear`nmov edx, loc_90ED4`nmov eax, loc_90EC4`nACTION_CALL`ncall loc_5D0C8"),
    @("call loc_52908`nACTION_CALL`ncall loc_4F548", "call loc_52908`nHOST_HOOK HookMenuHide`nACTION_CALL`ncall loc_4F548"),
    @("call loc_52908`nmov eax, [esp+0x11]", "call loc_52908`nHOST_HOOK HookMenuHide`nmov eax, [esp+0x11]")
)
foreach ($pair in $anchors) {
    $old = $pair[0]
    if ([regex]::Matches($source, [regex]::Escape($old)).Count -ne 1) {
        throw "Expected one target for native menu lifecycle at $old"
    }
    $source = $source.Replace($old, $pair[1])
}
[IO.File]::WriteAllText($path, "extern _HookMenuSkipIntros`nextern _HookMenuClear`nextern _HookMenuHide`n" + $source, [Text.Encoding]::ASCII)
