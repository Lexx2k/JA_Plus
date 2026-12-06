# The main menu's loose art (host-menu.c): at the point where the menu has stored its first background value (loc_229D18), HookMenuArt puts the loose sky and the label sheets in.
$path = Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'
$source = [IO.File]::ReadAllText($path).Replace("`r`n", "`n")
$old = "mov [loc_229D18], eax`nxor ebx, ebx`nxor ecx, ecx`nloc_4FEA5:`n"
$new = "mov [loc_229D18], eax`nHOST_HOOK HookMenuArt`nxor ebx, ebx`nxor ecx, ecx`nloc_4FEA5:`n"
if (!$source.Contains($old)) { throw 'Expected menu art upload location missing.' }
$source = $source.Replace($old, $new)
[IO.File]::WriteAllText($path, "extern _HookMenuArt`n" + $source, [Text.Encoding]::ASCII)
Add-Content -LiteralPath (Join-Path $PSScriptRoot '..\..\temp\out\ja.asm') -Encoding ascii -Value 'global _guest_menu_sprites','_guest_menu_sprites equ loc_22A4EF'
