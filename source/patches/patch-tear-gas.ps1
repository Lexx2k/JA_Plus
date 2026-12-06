# DG loc_48736 and loc_1443E. Keep JA's six-byte cloud slot: a new tear cloud
# stores its original lifetime in the spare high byte of the remaining-rounds
# word. Zero there identifies stock clouds (including those from older saves).
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$ErrorActionPreference = 'Stop'
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")
function Swap([string]$before, [string]$after) {
    if ([regex]::Matches($script:source, [regex]::Escape($before)).Count -ne 1) {
        throw "Tear gas: expected one match for $before"
    }
    $script:source = $script:source.Replace($before, $after)
}

Swap "mov ecx, 0x3`nACTION_UNCONDITIONAL_SHORT_JUMP_FORWARD`njmp loc_385B4" @"
movzx eax, byte [esi*8+loc_100A18]
mov ecx, 0x0303
cmp byte [eax+loc_284E58], 3
jne loc_385DD
mov ecx, 0x0505
jmp loc_385DD
"@
Swap 'mov word [eax+loc_22A452], 0x3' 'mov word [eax+loc_22A452], 2'
Swap "jz loc_38585`nmov edx, [ecx+loc_22A450]" @"
jz loc_38585
cmp byte [ecx+loc_22A450+1], 0
je native_cloud_update
dec byte [ecx+loc_22A450]
jz expire_cloud
cmp byte [ecx+loc_22A450+1], 5
jne grow_tear_cloud
test byte [ecx+loc_22A450], 1
jnz apply_tear_cloud
grow_tear_cloud:
inc word [ecx+loc_22A452]
apply_tear_cloud:
movzx edx, word [ecx+loc_22A452]
mov ebx, 4
call loc_38B60
jmp loc_38585
native_cloud_update:
mov edx, [ecx+loc_22A450]
"@
Swap "jg loc_38585`nmov ebx, 0x63" "jg loc_38585`nexpire_cloud:`nmov ebx, 0x63"
[IO.File]::WriteAllText($Path, $source, [Text.Encoding]::ASCII)
