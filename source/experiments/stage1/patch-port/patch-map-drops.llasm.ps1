# Stage 1 example: src\patches\patch-map-drops.ps1 ported to SR's llasm listing.
# Same method as today (text replacement with an anchor check), different target text:
# the x86 patch saves all registers, computes three arguments in assembly and calls _HostMapEnemyDrops;
# in llasm a C function is called with typed arguments ("*" marks a guest pointer, which llasm.js
# converts to a host pointer, also in the -ptrofs build), and registers need no saving.
param([string]$Dir = (Join-Path $PSScriptRoot '..\llasm-build\in'))
$code = Join-Path $Dir 'seg01_code.llinc'
$ext = Join-Path $Dir 'extern.llinc'
$s = [IO.File]::ReadAllText($code).Replace("`r`n", "`n")
$old = "proc loc_3ABAC`n;mov ebx, 0x7`n"
$new = @"
proc loc_3ABAC
; Preserve the native spill path and its scripted quest-item bookkeeping.
;movzx eax, byte [loc_22A039] / imul ebx, eax, 0xb1 / movzx edx, byte [ebx+loc_222C12]
load8z tmp1, loc_22A039, 1
mul tmp2, tmp1, 0xb1
mov tmpadr, loc_222C12
add tmpadr, tmpadr, tmp2
load8z tmp3, tmpadr, 1
call HostMapEnemyDrops tmp1, esi, tmp3
;mov ebx, 0x7

"@
if ($s.Contains('call HostMapEnemyDrops')) { return }
if (!$s.Contains($old)) { throw 'Native enemy spill anchor missing.' }
[IO.File]::WriteAllText($code, $s.Replace($old, $new.Replace("`r`n", "`n")), [Text.Encoding]::ASCII)
Add-Content -Path $ext -Value 'funcv HostMapEnemyDrops sector, *soldier, quest_item' -Encoding ascii
