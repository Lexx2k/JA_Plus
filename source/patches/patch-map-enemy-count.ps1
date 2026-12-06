$ErrorActionPreference = 'Stop'
$file = Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'
$source = [IO.File]::ReadAllText($file)
$pattern = '(?m)^loc_37C39:\r?\n(?=imul ebp, edi, 0xb1)'
if ([regex]::Matches($source, $pattern).Count -ne 1) { throw 'Campaign garrison initialization was not found' }
$patch = @'
extern _host_map_enemy_counts
loc_37C39:
mov al, [_host_map_enemy_counts+edi]
test al, al
jz loc_37C39_stock
mov [esi+loc_22979D], al
loc_37C39_stock:
'@
[IO.File]::WriteAllText($file, [regex]::Replace($source, $pattern, $patch + "`n"), [Text.Encoding]::ASCII)
