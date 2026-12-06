$ErrorActionPreference = 'Stop'
$file = Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'
$source = [IO.File]::ReadAllText($file).Replace("`r`n", "`n")
$hooks = @(
    ,@('call loc_5F94C', 'HookScriptMorning', 1)
    ,@('call loc_60680', 'HookScriptDebrief', 1)
    ,@('call loc_2E918', 'HookScriptSectorEntry', 3)
    ,@('loc_37A0C:', 'HookScriptNewCampaign', 1)
    ,@('loc_5F5AC:', 'HookScriptJackCue', 1)
    ,@('loc_5F76C:', 'HookScriptBrendaCue', 1)
    ,@('loc_62360:', 'HookScriptShipmentBegin', 1)
    ,@('call loc_62360', 'HookScriptShipmentEnd', 1)
)
foreach ($hook in $hooks) {
    $pattern = '(?m)^' + [regex]::Escape($hook[0]) + '\r?$'
    if ([regex]::Matches($source, $pattern).Count -ne $hook[2]) {
        throw "Unexpected campaign script hook sites for $($hook[1])"
    }
    $source = [regex]::Replace($source, $pattern, { param($site) "$($site.Value)`nHOST_HOOK $($hook[1])" })
}
$hardcoded = @(
    ,@("cmp dword [loc_22A014], 0x1e", "ACTION_CONDITIONAL_JUMP_FORWARD`njl near loc_61FEE", "HookScriptVirusThreshold")
    ,@("cmp eax, 0xa", "ACTION_CONDITIONAL_JUMP_FORWARD`njge loc_6066B", "HookScriptHeatChance", "jae loc_6066B")
)
foreach ($hook in $hardcoded) {
    $needle = "$($hook[0])`n$($hook[1])"
    if ([regex]::Matches($source, [regex]::Escape($needle)).Count -ne 1) {
        throw "Unexpected campaign threshold site for $($hook[2])"
    }
    $branch = if ($hook.Count -gt 3) { "ACTION_CONDITIONAL_JUMP_FORWARD`n$($hook[3])" } else { $hook[1] }
    $source = $source.Replace($needle, "HOST_HOOK $($hook[2])`n$branch")
}
$externs = $(@($hooks | ForEach-Object { "extern _$($_[1])" }) + @($hardcoded | ForEach-Object { "extern _$($_[2])" })) -join "`n"

# Gates wrap complete presentation blocks so quest flags and campaign results stay native.
function Replace-ScriptAnchor([string]$original, [string]$replacement) {
    if ([regex]::Matches($script:source, [regex]::Escape($original)).Count -ne 1) {
        throw "Unexpected campaign scene anchor: $original"
    }
    $script:source = $script:source.Replace($original, $replacement)
}
$sceneHooks = @(
    ,@("Publisher", "jnz near loc_66AED", "mov ebx, loc_912B8`nxor edx, edx", "script_after_publisher")
    ,@("TitleOne", "call loc_756A0", "mov ebx, loc_912C8`nmov edx, 0x50", "script_after_title_one")
    ,@("TitleTwo", "call loc_5BFF8", "mov ebx, loc_912B8`nxor edx, edx", "loc_66717")
    ,@("Prologue", "jz loc_502DD", "HOST_HOOK HookMenuClear", "loc_502DD")
    ,@("VictoryScene", "call loc_67250", "ACTION_CALL`ncall loc_5F2F8", "script_after_victory")
    ,@("DismissalScene", "loc_4FC96:", "mov edx, loc_90E50", "loc_4FCC4")
    ,@("DefeatScene", "loc_4FCAE:", "mov edx, loc_90E70", "loc_4FCC4")
    ,@("SantinoSpeech", "call loc_67250", "ACTION_CALL`ncall loc_5F4C4", "script_after_santino_speech")
    ,@("GuideOffer", "loc_604E3:", "ACTION_CALL`ncall loc_62A00", "loc_60644")
    ,@("LabNegotiations", "loc_5FBC7:", "mov bh, [loc_22A067]", "loc_5FDF2")
    ,@("PlantWarning", "loc_5FE5E:", "cmp byte [loc_22A04D], 0x0", "loc_5FF22")
)
foreach ($scene in $sceneHooks) {
    $name, $prefix, $rest, $target = $scene
    Replace-ScriptAnchor "$prefix`n$rest" "$prefix`nHOST_HOOK HookScript$name`nACTION_CONDITIONAL_JUMP_FORWARD`njz near $target`n$rest"
}
$sceneValues = @(
    ,@("NegotiationHarvest", "cmp dword [loc_229FBC], 0x10", "ACTION_CONDITIONAL_JUMP_FORWARD`njg loc_5FC00")
    ,@("NegotiationControlled", "cmp dword [loc_229FB8], 0x20", "ACTION_CONDITIONAL_JUMP_FORWARD`njle near loc_5FDF2")
    ,@("ExclusiveHarvest", "cmp dword [loc_229FBC], 0x14", "ACTION_CONDITIONAL_JUMP_FORWARD`njg loc_5FC32")
    ,@("ExclusiveControlled", "cmp dword [loc_229FB8], 0x28", "ACTION_CONDITIONAL_JUMP_FORWARD`njle near loc_5FDF2")
    ,@("ExclusiveDelay", "mov eax, 0x3", "ACTION_CALL`ncall loc_53538`nmov cl, [loc_22A067]")
    ,@("AttackGarrison", "cmp eax, 0x6", "ACTION_CONDITIONAL_JUMP_FORWARD`njg loc_5FEE1`nxor eax, eax`nmov al, [loc_229971]")
    ,@("AttackGarrison", "cmp eax, 0x6", "ACTION_CONDITIONAL_JUMP_FORWARD`njg loc_5FEE1`nxor eax, eax`nmov al, [loc_229983]")
    ,@("AttackGarrison", "cmp eax, 0x6", "ACTION_CONDITIONAL_JUMP_FORWARD`njle loc_5FF22")
    ,@("GuideTeamLimit", "cmp eax, 0x8", "ACTION_CONDITIONAL_JUMP_FORWARD`njge near loc_60644")
    ,@("Dismissal", "cmp eax, 0x4", "ACTION_CONDITIONAL_JUMP_FORWARD`njle loc_60756")
    ,@("Dismissal", "cmp eax, 0x4", "ACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_60A31")
    ,@("Bankruptcy", "cmp dword [loc_229FC4], 0x0", "ACTION_CONDITIONAL_JUMP_FORWARD`njge loc_6233A")
    ,@("ShipmentClueDays", "sub edx, 0x5", "cmp edx, ecx`nACTION_CONDITIONAL_JUMP_FORWARD`njg loc_3C566")
    ,@("ResearchWithoutJournal", "mov byte [loc_22A062], 0x3", "ACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD`njmp loc_61FE7")
    ,@("ResearchWithJournal", "mov [loc_22A062], cl", "mov [loc_22A4CF], al")
    ,@("PurifierReward", "add eax, 0x3e8", "mov [loc_92DD6], bl`nmov [loc_92DD8], ax")
    ,@("LabReward", "add edx, 0x1388", "mov [loc_92DD6], bl`nmov [loc_92DD8], dx")
    ,@("RescueReward", "add ecx, 0x3a98", "sar eax, 0x18`nmov [loc_92DD8], cx")
    ,@("SantinoWait", "cmp eax, 0x14", "ACTION_CONDITIONAL_JUMP_FORWARD`njl near loc_6D55F")
    ,@("SantinoWait", "cmp eax, 0x14", "ACTION_CONDITIONAL_JUMP_FORWARD`njge loc_1093F`ninc word [loc_22A484]")
)
foreach ($rule in $sceneValues) {
    $name, $instruction, $rest = $rule
    Replace-ScriptAnchor "$instruction`n$rest" "HOST_HOOK HookScript$name`n$rest"
}
$sceneAnchors = @(
    ,@("call loc_5BFF8`nmov ebx, 0xfa00`nmov eax, [loc_95678]", "call loc_5BFF8`nscript_after_publisher:`nmov ebx, 0xfa00`nmov eax, [loc_95678]")
    ,@("call loc_5BFF8`nHOST_HOOK HookScriptTitleTwo", "call loc_5BFF8`nscript_after_title_one:`nHOST_HOOK HookScriptTitleTwo")
    ,@("call loc_5F2F8`nACTION_CALL`ncall loc_62EB4", "call loc_5F2F8`nscript_after_victory:`nACTION_CALL`ncall loc_62EB4")
    ,@("call loc_5F4C4`nmov eax, 0x12c", "call loc_5F4C4`nscript_after_santino_speech:`nmov eax, 0x12c")
    ,@("loc_5EC00:`npush 0x0", "loc_5EC00:`nHOST_HOOK HookScriptCinemaCue`npush 0x0")
    ,@("loc_3C985:`npush esi", "loc_3C985:`nHOST_HOOK HookScriptWallCue`npush esi")
    ,@("movsd `nmovsd `nmovsd `nxor edx, edx`nmov edi, 0x63", "movsd `nmovsd `nmovsd `nHOST_HOOK HookScriptPurifierSectors`nxor edx, edx`nmov edi, 0x63")
)
foreach ($pair in $sceneAnchors) { Replace-ScriptAnchor $pair[0] $pair[1] }
$hookNames = @($sceneHooks + $sceneValues | ForEach-Object { $_[0] }) + @('CinemaCue', 'WallCue', 'PurifierSectors')
$externs += "`n" + (($hookNames | Select-Object -Unique | ForEach-Object { "extern _HookScript$_" }) -join "`n")
[IO.File]::WriteAllText($file, $externs + "`n" + $source, [Text.Encoding]::ASCII)
