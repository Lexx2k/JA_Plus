# Resolve the queued physical input at the first DOS keyboard read in each screen.
# The second read of an extended key retrieves a buffered scan and must stay intact.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
# Subtitles are controlled by the Sound setting. Remove the native keyboard
# toggle from all five handlers, including the unlisted dialogue handler.
$toggle = "mov edx, loc_1163BD`nmov eax, loc_9ADD1`nACTION_CALL`ncall loc_3F994`n"
if ([regex]::Matches($source,[regex]::Escape($toggle)).Count -ne 5) { throw 'Unexpected native subtitle toggle sites' }
$source = $source.Replace($toggle,"")
$sites = [ordered]@{
    '1350E'='Field'; '53BB3'='Inventory'; '489FA'='Prep'; '426D0'='Guard'; '201DC'='Aim'
    '4F4A8'='Office'; '253C3'='Prompt'; '1CD4C'='Traversal'; '2817B'='Message'
    '50142'='Menu'; '4F664'='Menu'; '4F979'='Menu'; '5BE18'='Intro'; '5E3DC'='Intro'; '5E755'='Intro'; '5E975'='Intro'
}
foreach ($site in $sites.Keys) {
    $label = "`nloc_${site}:`n"
    $start = $source.IndexOf($label)
    $read = $source.IndexOf("call loc_560F4`n", $start)
    if ($start -lt 0 -or $read -lt $start -or $read - $start -gt 1500) { throw "Missing keyboard read at $site" }
    $source = $source.Insert($read, "HOST_HOOK HookKeys$($sites[$site])`n")
}
# These choice menus fit on one page. Route page and endpoint keys to the
# first/last choice and reuse the native highlight and pointer redraw.
foreach ($site in '50142','4F664','4F979') {
    $pos = $source.IndexOf("`nloc_${site}:`n")
    $dispatch = $source.IndexOf("cmp al, 0x48`n",$pos)
    if ($pos -lt 0 -or $dispatch -lt $pos -or $dispatch - $pos -gt 1200) { throw "Missing menu navigation at $site" }
    $jump = @"
cmp al, 0x47
je menu_first_$site
cmp al, 0x49
je menu_first_$site
cmp al, 0x4f
je menu_last_$site
cmp al, 0x51
jne menu_arrow_$site
menu_last_${site}:
"@
    if ($site -eq '50142') {
        $jump += @"

mov ecx, 2
jmp menu_end_select
menu_first_${site}:
xor ecx, ecx
menu_end_select:
push ecx
ACTION_CALL
call loc_67BF0
mov eax, [esp+0xc]
test eax, eax
js menu_end_draw
xor edx, edx
ACTION_CALL
call loc_4FD48
menu_end_draw:
pop eax
mov [esp+0x8], eax
jmp loc_501C3
"@
    } else {
        $last = if ($site -eq '4F664') { '4F6D5' } else { '4F9E8' }
        $draw = if ($site -eq '4F664') { '4F6ED' } else { '4FA00' }
        $jump += "`njmp loc_$last`nmenu_first_${site}:`nmov byte [esp+0x10], 0`njmp loc_$draw"
    }
    $source = $source.Insert($dispatch,$jump.Replace("`r`n","`n") + "`nmenu_arrow_${site}:`n")
}
# The two new extended commands are consumed in the tactical dispatcher only.
$anchor = "call loc_560F4`nHOST_HOOK HookGroupFkey"
if (!$source.Contains($anchor)) { throw 'Missing tactical extended key dispatcher' }
$source = $source.Replace($anchor, "call loc_560F4`ncmp al, 0xf1`nje tactical_stance_key`ncmp al, 0xf2`njne tactical_other_key`ntactical_stance_key:`nHOST_HOOK HookStanceKey`njmp loc_1409B`ntactical_other_key:`nHOST_HOOK HookGroupFkey")
$source = "extern _HookStanceKey`n" + $source
$head = ($sites.Values | Sort-Object -Unique | ForEach-Object { "extern _HookKeys$_" }) -join "`n"
[IO.File]::WriteAllText($Path,"$head`n$source",[Text.Encoding]::ASCII)
