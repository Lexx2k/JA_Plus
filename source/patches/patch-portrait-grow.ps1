# The speech portrait grows and shrinks one picture per step (host part: HookPortraitGrowStep in
# host-portrait-grow.c, which describes it; docs\portrait-grow.md). loc_29428 draws one step of the
# large face over a merc's box and then waited 30 ms in the calibrated busy loop loc_67250; the
# hook waits for the next picture of the window instead.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$ErrorActionPreference = 'Stop'
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")

function Swap([string]$before, [string]$after) {
    if ([regex]::Matches($script:source, [regex]::Escape($before)).Count -ne 1) {
        throw "Portrait grow patch expected one match for $before"
    }
    $script:source = $script:source.Replace($before, $after)
}

Swap "mov eax, 0x1e`nACTION_CALL`ncall loc_67250`nadd esp, 0x18`npop ebp`npop edi`npop esi`nret 0x8`nalign 4`nloc_29544:" `
     "HOST_HOOK HookPortraitGrowStep`nadd esp, 0x18`npop ebp`npop edi`npop esi`nret 0x8`nalign 4`nloc_29544:"

# test aid (JA_PORTRAIT_GROW_TEST): a merc speaks at given times, from the tactical input pass
Swap "HOST_HOOK HookTacticalMouthTick`ncall zoom_tick`n" "HOST_HOOK HookTacticalMouthTick`nHOST_HOOK HookPortraitGrowTest`ncall zoom_tick`n"

[IO.File]::WriteAllText($Path, "extern _HookPortraitGrowStep`nextern _HookPortraitGrowTest`n`n" + $source, [Text.Encoding]::ASCII)
