# Map overrides: enemy equipment. After the encounter's equipment call (loc_2F00D: soldier in ebx),
# HookMapEnemyEquipment (host-maps.c) sets the hand items, armour, health, profile values and
# reserve drops of the sector's map override and sets up each changed item again (loc_53708,
# loc_15BB8). The routine used to be written here in assembly.
$file = Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'
$source = [IO.File]::ReadAllText($file).Replace("`r`n", "`n")
$old = "loc_2F00D:`nmov eax, ebx`nACTION_CALL`ncall loc_2FCE4`n"
if ([regex]::Matches($source, [regex]::Escape($old)).Count -ne 1) { throw 'Enemy roster equipment call was not found' }
$source = $source.Replace($old, $old + "HOST_HOOK HookMapEnemyEquipment`n")
[IO.File]::WriteAllText($file, "extern _HookMapEnemyEquipment`n" + $source, [Text.Encoding]::ASCII)