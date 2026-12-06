# Map overrides: enemy drops. Where a dead enemy spills his reserve items (loc_3ABAC, before the
# native spill path and its scripted quest-item bookkeeping), HookMapEnemyDrops (host-maps.c)
# replaces those items with the drops of the sector's map override.
$p = Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'
$s = [IO.File]::ReadAllText($p).Replace("`r`n", "`n")
$old = "loc_3ABAC:`nmov ebx, 0x7"
$new = "loc_3ABAC:`nHOST_HOOK HookMapEnemyDrops`nmov ebx, 0x7"
if ($s.Contains('HOST_HOOK HookMapEnemyDrops')) { return }
if (!$s.Contains($old)) { throw 'Native enemy spill anchor missing.' }
[IO.File]::WriteAllText($p, $s.Replace($old, $new), [Text.Encoding]::ASCII)
Add-Content -LiteralPath (Join-Path $PSScriptRoot '..\..\temp\out\ja.asm') -Encoding ascii -Value 'extern _HookMapEnemyDrops'
