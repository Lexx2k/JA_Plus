# Preserve JA's assignment, treatment, repair and overnight calculations. Widen
# only the campaign loops; tactical actors 8-47 retain their original roles.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
$hooks = [Collections.Generic.HashSet[string]]::new()

function Replace-InRoutine([string]$start, [string]$end, [string]$old, [string]$new, [int]$count = 1) {
    $from = $script:source.IndexOf("`n$($start):`n")
    if ($from -lt 0) { throw "Expanded roster base: missing routine $start." }
    $to = $script:source.IndexOf("`n$($end):`n", $from + 1)
    if ($to -lt 0) { throw "Expanded roster base: missing routine $end." }
    $routine = $script:source.Substring($from, $to - $from)
    $found = [regex]::Matches($routine, [regex]::Escape($old)).Count
    if ($found -ne $count) { throw "Expanded roster base: $start expected $count match(es), found $found for $old." }
    foreach ($match in [regex]::Matches($new, 'HOST_HOOK (\w+)')) {
        [void]$script:hooks.Add($match.Groups[1].Value)
    }
    $script:source = $script:source.Substring(0, $from) + $routine.Replace($old, $new) + $script:source.Substring($to)
}

Replace-InRoutine loc_4811C loc_481C0 "loc_481B2:`n" "loc_481B2:`nHOST_HOOK HookRosterDutyMenu`n"
Replace-InRoutine loc_4891C loc_4A2C8 "mov [ebp+0x17e], al`nACTION_CALL`ncall loc_51178" "HOST_HOOK HookRosterDutySelected`nmov [ebp+0x17e], al`nACTION_CALL`ncall loc_51178"
Replace-InRoutine loc_4891C loc_4A2C8 'mov [ebp+0x17e], bh' 'HOST_HOOK HookRosterFallbackEbp'
Replace-InRoutine loc_4891C loc_4A2C8 "mov [ebp+0x17e], al`nloc_48B2D:" "HOST_HOOK HookRosterFallbackEbp`nloc_48B2D:"
Replace-InRoutine loc_478A4 loc_47A85 'mov [esi+0x17e], dl' 'HOST_HOOK HookRosterFallbackEsi'
Replace-InRoutine loc_478A4 loc_47A85 'mov [esi+0x17e], dh' 'HOST_HOOK HookRosterFallbackEsi'

Replace-InRoutine loc_51068 loc_5113C "loc_51112:`n" "loc_51112:`nHOST_HOOK HookRosterPayroll`n"
Replace-InRoutine loc_445DC loc_44634 'mov eax, [ebx+loc_100958]' 'HOST_HOOK HookRosterRefundRecord'
Replace-InRoutine loc_445DC loc_44634 'cmp ebx, 0x20' 'HOST_HOOK HookRosterRefundLimit'
Replace-InRoutine loc_4B3F0 loc_4B458 "inc esi`nadd ebx, 0x200`ncmp esi, 0x8" 'HOST_HOOK HookRosterPassiveNext'
Replace-InRoutine loc_4B48C loc_4B6E0 "inc edi`nadd esi, 0x200`ncmp edi, 0x8" 'HOST_HOOK HookRosterOvernightNext' 2
Replace-InRoutine loc_48418 loc_48684 "inc eax`nadd edx, 0x200`ncmp eax, 0x8" 'HOST_HOOK HookRosterDoctorCountNext'
Replace-InRoutine loc_48418 loc_48684 "inc edx`nadd eax, 0x200`nmov [esp+0xc], edx`ncmp edx, 0x8" "HOST_HOOK HookRosterDoctorAllocateNext`nmov [esp+0xc], edx"
Replace-InRoutine loc_48418 loc_48684 "inc ebx`nadd edx, 0x200`ncmp ebx, 0x8" 'HOST_HOOK HookRosterDoctorRemainderNext'
Replace-InRoutine loc_48418 loc_48684 "mov dl, [ebx+0x17a]" "mov dl, [ebx+0x17a]`nHOST_HOOK HookRosterDoctorSelfEdx" 2
Replace-InRoutine loc_48418 loc_48684 "mov al, [ecx+0x17a]" "mov al, [ecx+0x17a]`nHOST_HOOK HookRosterDoctorSelfEax"

Replace-InRoutine loc_21DB8 loc_21FC0 'mov [esi*2+loc_22A16A], ax' 'HOST_HOOK HookRosterInitializeSkillLevel'
Replace-InRoutine loc_21DB8 loc_21FC0 'add [ebp+loc_22A16A], ax' 'HOST_HOOK HookRosterAddInitialSkillLevel' 2
Replace-InRoutine loc_21DB8 loc_21FC0 'add edx, loc_22A15A' 'HOST_HOOK HookRosterInitializeSkill' 8
Replace-InRoutine loc_62A68 loc_62DA8 'cmp eax, 0x7' 'HOST_HOOK HookRosterSkillAllowed'
Replace-InRoutine loc_62A68 loc_62DA8 "mov edx, loc_22A15A`nadd eax, eax`nadd edx, eax" 'HOST_HOOK HookRosterSkillPointer'

# loc_45BBC applies overnight progress and writes actual pay, as well as animating
# the report. Leave native event timing and rendering calls in place.
$reportAnchor = @'
mov edi, eax
shl edi, 0x9
add edi, loc_FA958
cmp byte [edi+0x182], 0x0
ACTION_CONDITIONAL_JUMP_FORWARD
jz near loc_462B1
cmp eax, 0x8
ACTION_CONDITIONAL_JUMP_FORWARD
jge near loc_462B1
'@
$reportReplace = @'
HOST_HOOK HookRosterReportRecord
ACTION_CONDITIONAL_JUMP_FORWARD
jge near loc_462B1
cmp byte [edi+0x182], 0x0
ACTION_CONDITIONAL_JUMP_BACKWARD
jz near loc_45BE6
'@
Replace-InRoutine loc_45BBC loc_462E0 $reportAnchor.Replace("`r`n", "`n") $reportReplace.Replace("`r`n", "`n")
Replace-InRoutine loc_45BBC loc_462E0 "loc_45E77:`ncmp dword [esp+0x120], 0x9" "loc_45E77:`nHOST_HOOK HookRosterAllocateReportSkill`ncmp dword [esp+0x120], 0x9"


# End-of-day complaints, defections and firings share the report's portrait
# geometry when the expanded report is active.

Replace-InRoutine loc_44740 loc_448A8 "mov esi, edi`nshl esi, 0x9`nadd esi, loc_FA958`ncmp byte [esi+0x182], 0x0`nACTION_CONDITIONAL_JUMP_BACKWARD`njz near loc_44583`ncmp edi, 0x8`nACTION_CONDITIONAL_JUMP_BACKWARD`njge near loc_44583" "HOST_HOOK HookRosterRiskNext`njc near loc_44583`njz loc_44750"
Replace-InRoutine loc_448A8 loc_44C10 "mov ebp, ebx`nshl ebp, 0x9`nadd ebp, loc_FA958`nmov [esp+0xc], ebx`ncmp byte [ebp+0x182], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz near loc_44C06`ncmp ebx, 0x8`nACTION_CONDITIONAL_JUMP_FORWARD`njge near loc_44C06" "mov [esp+0xc], ebx`nHOST_HOOK HookRosterComplaintNext`njc near loc_44C06`njz loc_448B9"
Replace-InRoutine loc_44C10 loc_44D28 "mov ah, [esi+0x382]`nadd esi, 0x200`ntest ah, ah`nACTION_CONDITIONAL_JUMP_BACKWARD`njz near loc_44373`ncmp ebp, 0x8`nACTION_CONDITIONAL_JUMP_BACKWARD`njge near loc_44373" "HOST_HOOK HookRosterGrudgeNext`njc near loc_44373`njz loc_44C29"
Replace-InRoutine loc_44E7C loc_45010 "add edi, 0x200`ninc ebx`nmov ebp, edi`nmov [esp], ebx`ncmp byte [edi+0x182], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz near loc_44FF4`ncmp byte [edi+0x183], 0x0`nACTION_CONDITIONAL_JUMP_FORWARD`njz near loc_44FF4`ncmp ebx, 0x8`nACTION_CONDITIONAL_JUMP_FORWARD`njge near loc_44FF4" "inc ebx`nmov [esp], ebx`nHOST_HOOK HookRosterPeerNext`njc near loc_44FF4`njz loc_44EBD`nmov ebp, edi"
Replace-InRoutine loc_45010 loc_4508C "sub esp, 0x8`nmov ecx, 0x8" "sub esp, 0x10`nmov ecx, 0x10"
Replace-InRoutine loc_45010 loc_4508C "mov edx, 0x8`nmov ecx, edx" "HOST_HOOK HookRosterPeerRandomCount`nmov ecx, edx"
Replace-InRoutine loc_45010 loc_4508C "mov eax, [eax*4+loc_100958]" "HOST_HOOK HookRosterPeerRecord"
Replace-InRoutine loc_45010 loc_4508C "add esp, 0x8" "add esp, 0x10"

# The old dismissal picker is part of the salary deficit loop. Keep the dialog,
# accounting and firing action, but use the current report page for hit-testing.
Replace-InRoutine loc_4508C loc_45100 "loc_4508C:`n" "loc_4508C:`nHOST_HOOK HookRosterUnpaidMode`njnc roster_unpaid_marks_legacy`nret`nroster_unpaid_marks_legacy:`n"
Replace-InRoutine loc_45100 loc_455B4 "call loc_513B8`n" "call loc_513B8`nHOST_HOOK HookRosterUnpaidCount`n" 2
Replace-InRoutine loc_45100 loc_455B4 "loc_451C6:`n" "loc_451C6:`nHOST_HOOK HookRosterUnpaidMode`njc roster_unpaid_hover_done`n"
Replace-InRoutine loc_45100 loc_455B4 "jl loc_451C6`ncmp byte [esp+0x10], 0x0" "jl loc_451C6`nroster_unpaid_hover_done:`ncmp byte [esp+0x10], 0x0"
Replace-InRoutine loc_45100 loc_455B4 "loc_452B3:`n" "loc_452B3:`nHOST_HOOK HookRosterUnpaidPick`njnc roster_unpaid_legacy`njz near loc_45512`njmp roster_unpaid_selected`nroster_unpaid_legacy:`n"
Replace-InRoutine loc_45100 loc_455B4 "loc_452DD:`n" "loc_452DD:`nHOST_HOOK HookRosterUnpaidMode`njc near loc_45512`n"
Replace-InRoutine loc_45100 loc_455B4 "jz loc_452DD`nxor eax, eax`nmov al, [esi+0x179]" "jz loc_452DD`nroster_unpaid_selected:`nxor eax, eax`nmov al, [esi+0x179]"
Replace-InRoutine loc_44740 loc_455B4 "ACTION_CALL`ncall loc_50908" "HOST_HOOK HookRosterReportPortrait`nACTION_CALL`ncall loc_50908" 7

Replace-InRoutine loc_42378 loc_4247C "loc_42378:`n" "loc_42378:`nHOST_HOOK HookRosterCloseAssignments`njnc roster_assignments_legacy`nret`nroster_assignments_legacy:`n"
Replace-InRoutine loc_455B4 loc_455FC "cmp edx, 0x8" "HOST_HOOK HookRosterNightResetNext"



# Morning defections shuffle all hired mercs and log their native departure
# messages. Grow the two local byte arrays and retain the other local slots.
Replace-InRoutine loc_43F54 loc_4420C 'sub esp, 0x20' 'sub esp, 0x30'
Replace-InRoutine loc_43F54 loc_4420C 'add esp, 0x20' 'add esp, 0x30'
Replace-InRoutine loc_43F54 loc_4420C '[esp+0x1c]' '[esp+0x2c]' 3
Replace-InRoutine loc_43F54 loc_4420C '[esp+0x18]' '[esp+0x28]' 4
Replace-InRoutine loc_43F54 loc_4420C '[esp+0x14]' '[esp+0x24]' 2
Replace-InRoutine loc_43F54 loc_4420C '[esp+0x10]' '[esp+0x20]' 3
Replace-InRoutine loc_43F54 loc_4420C '[esp+eax+0x8]' '[esp+eax+0x10]'
Replace-InRoutine loc_43F54 loc_4420C '[esp+ecx+0x8]' '[esp+ecx+0x10]' 2
Replace-InRoutine loc_43F54 loc_4420C '[esp+ebx+0x8]' '[esp+ebx+0x10]'
Replace-InRoutine loc_43F54 loc_4420C "mov ecx, 0x8`nmov eax, esp" "mov ecx, 0x10`nmov eax, esp"
Replace-InRoutine loc_43F54 loc_4420C "mov [esp+0x20], bl`nmov esi, 0x8" "HOST_HOOK HookRosterMorningCount`nmov [esp+0x20], bl"
Replace-InRoutine loc_43F54 loc_4420C 'mov eax, [eax*4+loc_100958]' 'HOST_HOOK HookRosterPeerRecord'
Replace-InRoutine loc_43F54 loc_4420C 'mov eax, [ebx+loc_100958]' 'HOST_HOOK HookRosterRefundRecord' 3
Replace-InRoutine loc_43F54 loc_4420C 'mov eax, [ecx*4+loc_100958]' 'HOST_HOOK HookRosterMorningRecordEcx' 2
Replace-InRoutine loc_43F54 loc_4420C 'cmp ebx, 0x20' 'HOST_HOOK HookRosterMorningLookupLimit'
Replace-InRoutine loc_43F54 loc_4420C "loc_441FE:`ninc ebx`ncmp ebx, 0x8" "loc_441FE:`ninc ebx`ncmp ebx, esi"

$externs = $hooks | Sort-Object | ForEach-Object { "extern _$_" }
[IO.File]::WriteAllText($Path, (($externs -join "`n") + "`n" + $source), [Text.Encoding]::ASCII)
