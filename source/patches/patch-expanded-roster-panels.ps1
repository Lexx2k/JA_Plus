# Team Gear and After Action Report use the original ASSMAP/BASSMAP art as
# their backgrounds. The host draws the expanded overview and sends its
# selections back through the same native assignment/gear/dismissal paths.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
function Swap([string]$anchor, [string]$replacement) {
    $count = [regex]::Matches($script:source, [regex]::Escape($anchor)).Count
    if ($count -ne 1) { throw "Expanded roster panels: expected one instance of '$anchor', found $count." }
    $script:source = $script:source.Replace($anchor, $replacement)
}

Swap "loc_4891C:`npush ebx" "loc_4891C:`nHOST_HOOK HookExpandedGearReset`npush ebx"
Swap "loc_44380:`npush ebx" "loc_44380:`nHOST_HOOK HookExpandedReportReset`npush ebx"
Swap "loc_4420C:`npush ebx" "loc_4420C:`nHOST_HOOK HookExpandedPanelsFaces`npush ebx"
Swap "loc_478A4:`npush ebx" "loc_478A4:`nHOST_HOOK HookExpandedPanelsFaces`npush ebx"
Swap "loc_4508C:`nHOST_HOOK HookRosterUnpaidMode" "loc_4508C:`nHOST_HOOK HookExpandedReportPaid`nHOST_HOOK HookRosterUnpaidMode"
Swap "call loc_65B40`nxor bh, bh" "call loc_65B40`nHOST_HOOK HookExpandedReportSettled`nxor bh, bh"

$anchor = "mov [loc_229D18], eax`nsub ebp, 0x200`nmov [esp+0x8], edx`nmov [esp], ebx`nloc_4425A:"
Swap $anchor ("mov [loc_229D18], eax`nHOST_HOOK HookExpandedReportPaint`nACTION_CONDITIONAL_JUMP_FORWARD`njnz near loc_44373`n" + $anchor.Substring($anchor.IndexOf("`n") + 1))
$anchor = "mov [loc_229D18], eax`nmov [loc_229C38], edx`nloc_478DE:"
Swap $anchor ("mov [loc_229D18], eax`nHOST_HOOK HookExpandedGearPaint`nACTION_CONDITIONAL_JUMP_FORWARD`njz roster_gear_native_draw`nmov byte [esp], 0x63`nACTION_UNCONDITIONAL_JUMP`njmp near loc_47A85`nroster_gear_native_draw:`n" + $anchor.Substring($anchor.IndexOf("`n") + 1))

# Overview click support keeps the native stack frame so the selected record
# still receives the game's normal assignment options and gear handling.
$gearStart = @'
cmp dword [loc_229C38], 0x63
ACTION_CONDITIONAL_JUMP_FORWARD
jnz near loc_491DC
mov ecx, loc_FA958
mov edi, 0x2f
'@.Replace("`r`n", "`n")
$gearDispatch = @'
cmp dword [loc_229C38], 0x63
ACTION_CONDITIONAL_JUMP_FORWARD
jnz near loc_491DC
HOST_HOOK HookExpandedGearClick
test eax, eax
ACTION_CONDITIONAL_JUMP_FORWARD
jz roster_gear_native_click
cmp eax, 2
ACTION_CONDITIONAL_JUMP_FORWARD
je near roster_gear_assignment
cmp eax, 3
ACTION_CONDITIONAL_JUMP_FORWARD
je near roster_gear_equipment
ACTION_UNCONDITIONAL_JUMP
jmp near loc_49EC7
roster_gear_native_click:
mov ecx, loc_FA958
mov edi, 0x2f
'@.Replace("`r`n", "`n")
Swap $gearStart $gearDispatch
$anchor = "jz near loc_49115`nmov ebp, [esp+0x90]"
Swap $anchor "jz near loc_49115`nroster_gear_assignment:`nmov ebp, [esp+0x90]"

# Translate the assignment artwork, text, cursor and hit testing together.
$y = '[_guest_roster_assignment_y]'
$anchor = "mov eax, 0x41`nACTION_CALL`ncall loc_46920`npush dword 0x12c`n"
Swap $anchor "cmp dword $y, 0`njne roster_assignment_place`n$anchor"
$anchor = "lea eax, [esi-0x3]`nmov ebx, 0xc`n"
Swap $anchor "roster_assignment_place:`nlea eax, [esi-0x3]`nmov ebx, 0xc`nadd ebx, $y`n"
Swap "call loc_467E4`nmov ebx, 0xc`nmov eax, 0x3b`n" "call loc_467E4`nmov ebx, 0xc`nadd ebx, $y`nmov eax, 0x3b`n"
Swap "add edx, 0x18`nmov [esp+0xa4], bl`n" "add edx, 0x18`nadd edx, $y`nmov [esp+0xa4], bl`n"
Swap "mov ebx, [loc_229D04]`ncmp ebx, 0xc`n" "mov ebx, [loc_229D04]`nsub ebx, $y`ncmp ebx, 0xc`n"
Swap "mov esi, [loc_229D04]`nlea ebx, [edx+0x13]`n" "mov esi, [loc_229D04]`nsub esi, $y`nlea ebx, [edx+0x13]`n"
$anchor = [regex]::Match($source, '(?s)loc_481C0:\n.*?(?=\nloc_48224:)').Value
if (-not $anchor.Contains("add edx, 0x13`n")) { throw 'Expanded roster panels: assignment menu labels missing.' }
Swap $anchor ($anchor.Replace("add edx, 0x13`n", "add edx, 0x13`nadd edx, $y`n"))
$anchor = [regex]::Match($source, '(?s)loc_48CF6:\n.*?(?=\nloc_48EA9:)').Value
$addLabelOffset = [regex]'add (?<reg>eax|edx), 0x13\n'
if ($addLabelOffset.Matches($anchor).Count -ne 4) { throw 'Expanded roster panels: expected four assignment hover labels.' }
Swap $anchor ($addLabelOffset.Replace($anchor, { param($match) $match.Value + "add $($match.Groups['reg'].Value), $y`n" }))
Swap "loc_48F29:`nACTION_CALL`ncall loc_4B148" "loc_48F29:`nadd edx, $y`nACTION_CALL`ncall loc_4B148"

$anchor = "jz loc_491A0`nmov ebp, [esp+0x90]"
Swap $anchor "jz loc_491A0`nroster_gear_equipment:`nmov ebp, [esp+0x90]"
Swap "loc_4A0BF:`nACTION_CALL`ncall loc_67C68" "loc_4A0BF:`nHOST_HOOK HookExpandedGearRightClick`nACTION_CONDITIONAL_JUMP_BACKWARD`njnz near roster_gear_equipment`nACTION_CALL`ncall loc_67C68"
# The native hover pass indexes portraits by column. Resolve that column to
# the visible soldier for both its tooltip and the highlighted stat row.
$anchor = "mov eax, [esp+0x8c]`ncmp byte [eax+loc_FAADA], 0x0"
Swap $anchor ("cmp dword [_guest_gear_strip_active], 0`nje roster_hover_stock`nmov eax, [esp+0x88]`ncmp dword [_guest_gear_visible+eax*4], 0`njmp roster_hover_tested`nroster_hover_stock:`n" + $anchor + "`nroster_hover_tested:")
$anchor = "mov [esp], ebx`ncmp byte [esi+0x182], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz near loc_474EF"
Swap $anchor ("mov [esp], ebx`ncmp dword [_guest_gear_strip_active], 0`nje roster_stat_stock`ncmp ebx, 8`njae near loc_474EF`nmov esi, [_guest_gear_visible+ebx*4]`ntest esi, esi`njz near loc_474EF`nmov edi, esi`nroster_stat_stock:`n" + $anchor.Substring($anchor.IndexOf("`n")+1))
$anchor = [regex]::Match($source, '(?s)loc_473EF:\n.*?(?=\nloc_474EF:)').Value
Swap $anchor ($anchor.Replace("mov al, [esi+0x17a]", "mov eax, [esp]").Replace("mov al, [edi+0x17a]", "mov eax, [esp]"))
# Use a native equipment screen for all selected mercs, including its
# previous/next buttons. Those buttons skip the intervening non-merc actors.
Swap "loc_49318:`nmov edx, [loc_229C38]" "loc_49318:`nHOST_HOOK HookExpandedGearCyclePrev`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_49344`nmov edx, [loc_229C38]"
Swap "loc_49374:`nmov edx, [loc_229C38]" "loc_49374:`nHOST_HOOK HookExpandedGearCycleNext`nACTION_CONDITIONAL_JUMP_FORWARD`njnz loc_493A0`nmov edx, [loc_229C38]"

# Stat-cell updates keep the original progression/sounds. Send only the
# animation's drawing steps to the expanded card renderer.
Swap "jz loc_45BE6`nlea eax, [edi+0x112]" "jz loc_45BE6`nHOST_HOOK HookExpandedReportCheckMerc`nlea eax, [edi+0x112]"
# Preserve JA's native animation and change only the displayed column.
$anchor = "mov dl, [esi+0x17a]`nmov ebx, [eax*2+loc_93F0E]"
Swap $anchor ($anchor.Replace("mov ebx,", "HOST_HOOK HookReportStatColumn`nmov ebx,"))
Swap "loc_4593D:`npush dword 0x140" "loc_4593D:`nHOST_HOOK HookExpandedReportAnimationFrame`nACTION_CONDITIONAL_JUMP_FORWARD`njnz near loc_45AE9`npush dword 0x140"
$anchor = "add edx, 0x2c`nACTION_CALL`ncall loc_47144`nloc_460E8:"
Swap $anchor "add edx, 0x2c`nHOST_HOOK HookExpandedReportHealth`nACTION_CONDITIONAL_JUMP_FORWARD`njz roster_report_health_native`nadd esp, 0x4`nACTION_UNCONDITIONAL_JUMP`njmp loc_460E8`nroster_report_health_native:`nACTION_CALL`ncall loc_47144`nloc_460E8:"
# Advance the native report modal normally after a handled pointer action.
# A portrait click still uses the original dismissal dialogue and settlement.
$anchor = "loc_65D69:`nmov ch, [loc_229CF4]"
Swap $anchor @'
loc_65D69:
HOST_HOOK HookExpandedReportClick
test eax, eax
ACTION_CONDITIONAL_JUMP_FORWARD
jz roster_report_native_click
cmp eax, 2
ACTION_CONDITIONAL_JUMP_FORWARD
je near roster_report_member_clicked
ACTION_UNCONDITIONAL_JUMP
jmp near loc_65F4B
roster_report_native_click:
mov ch, [loc_229CF4]
'@.Replace("`r`n", "`n")
$anchor = "jz near loc_65E82`npushfd`ncmp byte [_guest_custom_merc_active], 0`nje custom_fall_loc_65E82"
Swap $anchor ("jz near loc_65E82`nroster_report_member_clicked:`n" + $anchor.Substring($anchor.IndexOf("`n") + 1))

Swap "loc_65CA7:`nACTION_CALL`ncall loc_560F4`ncmp al, 0x2d" "loc_65CA7:`nACTION_CALL`ncall loc_560F4`nHOST_HOOK HookReportStripArrow`ncmp al, 0x2d"
$hooks = 'HookReportStripArrow', 'HookExpandedGearReset', 'HookExpandedReportReset', 'HookExpandedReportPaid', 'HookExpandedPanelsFaces', 'HookExpandedGearPaint',
    'HookExpandedReportPaint', 'HookExpandedGearClick', 'HookExpandedGearRightClick', 'HookExpandedGearCyclePrev',
    'HookExpandedGearCycleNext', 'HookExpandedReportCheckMerc', 'HookReportStatColumn', 'HookExpandedReportAnimationFrame',
    'HookExpandedReportHealth', 'HookExpandedReportClick',
    'HookExpandedReportSettled'
$externs = $hooks | ForEach-Object { "extern _$_" }
[IO.File]::WriteAllText($Path, "extern _guest_gear_strip_active`nextern _guest_gear_visible`nextern _guest_roster_assignment_y`n" + ($externs -join "`n") + "`n" + $source, [Text.Encoding]::ASCII)
