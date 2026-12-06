# Campaign integration. All anchors refer to the expanded native roster listing.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
function InsertBefore([string]$anchor, [string]$code, [int]$count = 1) {
    $found = [regex]::Matches($script:source, [regex]::Escape($anchor)).Count
    if ($found -ne $count) { throw "Custom merc: expected $count occurrences of '$anchor', found $found." }
    $script:source = $script:source.Replace($anchor, $code + "`n" + $anchor)
}

InsertBefore 'mov [loc_229FA4], ecx' 'HOST_HOOK HookCustomMercNew'
InsertBefore "loc_201D3:`nlea eax, [esp+0x60]" '; A.I.M. is open and the underlying frame is ready.'
$source = $source.Replace("loc_201D3:`n", "loc_201D3:`nHOST_HOOK HookCustomMercLaptop`n")

# Compare only the active campaign's custom profile. Other campaigns can contain
# their own expanded records. Preserve EFLAGS on fallthrough for existing code.
function Protect([string]$anchor,[string]$id,[string]$target, [string]$life = '') {
    $label = 'custom_fall_' + $target
    $alive = if ($life) { "cmp byte [$life], 0`njle $label`n" } else { '' }
    $code = "pushfd`ncmp byte [_guest_custom_merc_active], 0`nje $label`ncmp byte [$id], 98`njne $label`n${alive}popfd`njmp $target`n${label}:`npopfd"
    InsertBefore $anchor $code
}
# Grudge / voluntary departure, salary, and morale. The separate death paths remain native.
Protect "mov al, [eax+0x179]`nand eax, 0xff`nimul eax, eax, 0x5a`nmov ebx, _guest_profiles+0x0`nadd ebx, eax`nxor eax, eax`nmov al, [ebx+0x3a]" 'eax+0x179' 'loc_43FAD'
Protect "cmp byte [esi+0x183], 0x0`nACTION_CONDITIONAL_JUMP_BACKWARD`njz loc_44750" 'esi+0x179' 'loc_44750'
Protect "cmp byte [ebp+0x183], 0x0`nACTION_CONDITIONAL_JUMP_BACKWARD`njz loc_448B9" 'ebp+0x179' 'loc_448B9'
# The base game overwrites the number of arrivals with the size of its pending order.
# Include the already committed custom recruit in that day's arrival count.
InsertBefore 'mov [loc_22A02C], ax' "cmp byte [_guest_custom_merc_active], 0`nje custom_order_counted`ncmp word [loc_22A02C], 1`njne custom_order_counted`ninc eax`ncustom_order_counted:"
# Skip the A.I.M. FIRE overlay and left click, while keeping the slot's right-click action.
Protect "mov byte [esp+0x98], 0x1`ncmp byte [edx+0x19d], 0x0" 'edx+0x179' 'custom_aim_member' 'edx+0x183'
InsertBefore "loc_20C9D:`ntest al, 0x2" "custom_aim_member:`nmov al, [loc_229CF4]"
# Preparation team, tactical team, and strategic personnel management.
Protect "ACTION_CALL`ncall loc_67BF0`nmov ebx, 0x25`nmov edx, 0x34`nxor eax, eax`nACTION_CALL`ncall loc_467E4`nlea ebx, [ebp+0x16e]" 'ebp+0x179' 'loc_489AC' 'ebp+0x183'
Protect "mov [esp+0x88], esi`ncmp byte [esi+0x182], 0x0" 'esi+0x179' 'loc_65E82' 'esi+0x183'
InsertBefore "loc_45348:`nlea ebx, [esi+0x16e]" '; Dead personnel can still be removed.'
$source = $source.Replace("loc_45348:`n","loc_45348:`ncmp byte [_guest_custom_merc_active], 0`nje custom_fire_map`ncmp byte [esi+0x179], 98`njne custom_fire_map`ncmp byte [esi+0x183], 0`njg loc_452DD`ncustom_fire_map:`n")
$externs = @('HookCustomMercNew','HookCustomMercLaptop','guest_custom_merc_active') | ForEach-Object { "extern _$_" }
[IO.File]::WriteAllText($Path, ($externs -join "`n") + "`n" + $source, [Text.Encoding]::ASCII)
