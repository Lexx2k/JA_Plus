# The AI's damage estimate of an explosive (loc_72250 to loc_723D0) uses the projectile a launcher or
# mortar has loaded, or would load from the reserve, instead of the launcher item itself.
# HookEnemyPayload (host-maps.c) returns the payload (item in al, condition in ah; 0 for a normal
# item) and gives ecx what edx held; the listing keeps it on the stack ("push eax") for the rest of
# the routine, takes the item and the condition from it, and drops it before each return.
param([string]$Assembly = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$ErrorActionPreference = 'Stop'
$source = [IO.File]::ReadAllText($Assembly).Replace("`r`n", "`n")
$start = $source.IndexOf("loc_72250:`n")
$end = $source.IndexOf("loc_723D0:`n")
if ($start -lt 0 -or $end -le $start) { throw 'Enemy explosive damage estimator was not found.' }
$body = $source.Substring($start, $end - $start)
function Replace-Block($before, $after, $count = 1) {
    $before = $before.Replace("`r`n", "`n")
    if ([regex]::Matches($script:body, [regex]::Escape($before)).Count -ne $count) {
        throw "Unexpected enemy explosive damage estimator near $($before.Split("`n")[0])"
    }
    $script:body = $script:body.Replace($before, $after.Replace("`r`n", "`n"))
}
Replace-Block @'
mov ecx, edx
mov edi, ebx
mov al, [eax]
'@ @'
mov edi, ebx
HOST_HOOK HookEnemyPayload
push eax
test al, al
jnz ai_damage_projectile
mov al, [esi]
ai_damage_projectile:
cmp al, 143
jne ai_damage_native_item
mov bl, 75
jmp loc_722A8
ai_damage_native_item:
'@
Replace-Block @'
add eax, edx
movsx edx, byte [esi+0x1]
'@ @'
add eax, edx
cmp byte [esp], 0
je ai_damage_hand_condition
movsx edx, al
movsx ecx, byte [esp+1]
jmp loc_72378
ai_damage_hand_condition:
movsx edx, byte [esi+0x1]
'@
Replace-Block @'
movsx edx, byte [esi+0x1]
cmp edx, 0x1
ACTION_CONDITIONAL_JUMP_FORWARD
jnz loc_7236E
movsx edx, al
movsx ecx, byte [esi+0x2]
ACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD
jmp loc_72378
loc_7236E:
mov ecx, [edx+esi+0x3]
sar ecx, 0x18
movsx edx, al
loc_72378:
'@ @'
movsx edx, al
movsx ecx, byte [esi+0x2]
loc_72378:
'@
Replace-Block @'
pop ebp
pop edi
pop esi
pop ecx
ret
'@ @'
add esp, 4
pop ebp
pop edi
pop esi
pop ecx
ret
'@ 2
$source = "extern _HookEnemyPayload`n" + $source.Substring(0, $start) + $body + $source.Substring($end)
[IO.File]::WriteAllText($Assembly, $source, [Text.Encoding]::ASCII)
