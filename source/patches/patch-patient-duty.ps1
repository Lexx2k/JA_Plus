# Keep the native health check in the assignment menu. Remove an existing
# Patient assignment at full health and exclude already-covered patients from
# the day-end doctor's allocation. The treatment and recovery routines stay native.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
function Swap([string]$old, [string]$new) {
    if ([regex]::Matches($script:source, [regex]::Escape($old)).Count -ne 1) {
        throw "Patient duty: missing or ambiguous anchor: $old"
    }
    $script:source = $script:source.Replace($old, $new)
}

Swap "loc_48173:`nmov dl, [eax+0x183]" "loc_48173:`nHOST_HOOK HookPatientAssignment`nmov dl, [eax+0x183]"
Swap "loc_4B445:`ninc esi" "loc_4B445:`nHOST_HOOK HookPatientPassiveRecovery`ninc esi"
Swap "loc_462B1:`nACTION_CALL" "loc_462B1:`nHOST_HOOK HookPatientDayEnd`nACTION_CALL"
Swap "loc_484F9:`ninc ebp" "loc_484F9:`nHOST_HOOK HookPatientAllocation`njz loc_484FA`ninc ebp"

$source = "extern _HookPatientAssignment`nextern _HookPatientPassiveRecovery`nextern _HookPatientDayEnd`nextern _HookPatientAllocation`n`n" + $source
[IO.File]::WriteAllText($Path, $source, [Text.Encoding]::ASCII)
