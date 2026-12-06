# Reserve actors follow the 48 native soldiers. The eight field slots and all native
# save sizes stay intact. The appended soldier, pointer and portrait entries are
# addressed only by the expanded office roster.
param(
    [string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'),
    [string]$DataPath = (Join-Path (Split-Path $Path) 'seg02.inc')
)
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
$data = [IO.File]::ReadAllText($DataPath).Replace("`r`n", "`n")

function Swap([string]$needle, [string]$replacement) {
    if ([regex]::Matches($script:source, [regex]::Escape($needle)).Count -ne 1) {
        throw "Expanded roster: expected one site for '$needle'."
    }
    $script:source = $script:source.Replace($needle, $replacement)
}

$hooks = @(
    'HookRosterInitReserve', 'HookRosterNewCampaign', 'HookRosterRecruitCheck',
    'HookRosterRecruitSlot', 'HookRosterRecruitAssignment', 'HookRosterCountPending',
    'HookRosterConfirmPending', 'HookRosterCancelPending', 'HookRosterPackDeployment',
    'HookRosterProfileOnTeam', 'HookRosterProfilePending'
)
$source = (($hooks | ForEach-Object { "extern _$_" }) -join "`n") + "`n" + $source

Swap "jnz loc_37862`nmov eax, loc_100A18" "jnz loc_37862`nHOST_HOOK HookRosterInitReserve`nmov eax, loc_100A18"
Swap "HOST_HOOK HookCustomMercNew`n" "HOST_HOOK HookCustomMercNew`nHOST_HOOK HookRosterNewCampaign`n"

# Preserve the original full-team dialog and the three native hire/payment choices.
Swap "call loc_513B8`nand eax, 0xff`ncmp eax, 0x8`nACTION_CONDITIONAL_JUMP_FORWARD`njge near loc_207F4" `
     "call loc_513B8`nHOST_HOOK HookRosterRecruitCheck`nand eax, 0xff`ncmp eax, 0x8`nACTION_CONDITIONAL_JUMP_FORWARD`njge near loc_207F4"
Swap "call loc_513B8`nmov [esp+0x4], al`nand eax, 0xff`nmov ebp, loc_FA958" `
     "call loc_513B8`nHOST_HOOK HookRosterRecruitSlot`nmov [esp+0x4], al`nand eax, 0xff`nmov ebp, loc_FA958"
Swap "mov byte [ebp+0x19d], 0x1`ninc al" "mov byte [ebp+0x19d], 0x1`nHOST_HOOK HookRosterRecruitAssignment`ninc al"
Swap "jl loc_20F38`nmov eax, [esp+0x74]" "jl loc_20F38`nHOST_HOOK HookRosterCountPending`nmov eax, [esp+0x74]"
Swap "call loc_7576A`nxor al, al`nmovsx edx, al`ncmp edx, 0x8`nACTION_CONDITIONAL_JUMP_FORWARD`njl loc_21024" `
     "call loc_7576A`nHOST_HOOK HookRosterConfirmPending`nxor al, al`nmovsx edx, al`ncmp edx, 0x8`nACTION_CONDITIONAL_JUMP_FORWARD`njl loc_21024"
Swap "loc_200CC:`nadd esp, 0x4" "loc_200CC:`nHOST_HOOK HookRosterCancelPending`nadd esp, 0x4"
Swap "jz loc_43E07`nmov al, [loc_229FAC]" "jz loc_43E07`nHOST_HOOK HookRosterPackDeployment`nmov al, [loc_229FAC]"
Swap "ACTION_CONDITIONAL_JUMP_BACKWARD`njl loc_50AD6`nmov al, ah`npop edx" `
     "ACTION_CONDITIONAL_JUMP_BACKWARD`njl loc_50AD6`nmov al, ah`nHOST_HOOK HookRosterProfileOnTeam`npop edx"
Swap "ACTION_CONDITIONAL_JUMP_BACKWARD`njl loc_50B1A`nmov al, dh`npop edx" `
     "ACTION_CONDITIONAL_JUMP_BACKWARD`njl loc_50B1A`nmov al, dh`nHOST_HOOK HookRosterProfilePending`npop edx"

# Some host code still addresses original tables relative to stack_start.
# Move the three labeled regions past that anchor and leave their former bytes
# in place so every unrelated original-data offset keeps its meaning.
$added = [Text.StringBuilder]::new()
# These labels lie inside the relocated bytes but the executable uses them
# as negative offsets from the map tile table, never as soldier/actor fields.
$mapAliases = 'loc_100(?:699|69A|84A|859|85A|861|A09|A0A|A11|A12|A17)'
foreach ($extension in @(
    @{ First = 'loc_93428'; End = 'loc_93448'; Text = 'times 48 dd 0' },
    # loc_100954 is an indexed alias for the actor pointer table minus four.
    @{ First = 'loc_FA958'; End = 'loc_100958'; Text = "times 0xffc db 0`nloc_100954:`ndd 0" },
    @{ First = 'loc_100958'; End = 'loc_100A18'; Text = 'times 8 dd 0' }
)) {
    $start = $data.IndexOf("`n$($extension.First):`n", [StringComparison]::Ordinal) + 1
    $end = $data.IndexOf("`n$($extension.End):`n", [StringComparison]::Ordinal) + 1
    if ($start -lt 1 -or $end -le $start) {
        throw "Expanded roster: missing data region $($extension.First) through $($extension.End)."
    }
    $region = $data.Substring($start, $end - $start)
    $relocated = [regex]::Replace($region, "(?m)^(?:$mapAliases|loc_100954):\n", '')
    [void]$added.Append($relocated).Append($extension.Text).Append("`n")
    $bytes = [regex]::Replace($region, "(?m)^(?!${mapAliases}:)loc_[0-9A-Fa-f]+:\n", '')
    $data = $data.Substring(0, $start) + $bytes + $data.Substring($end)
}
$data = $data.TrimEnd() + "`nalign 4`n" + $added.ToString()

[IO.File]::WriteAllText($Path, $source, [Text.Encoding]::ASCII)
[IO.File]::WriteAllText($DataPath, $data, [Text.Encoding]::ASCII)
