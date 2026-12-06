$path = Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'
$source = [IO.File]::ReadAllText($path).Replace("`r`n", "`n")
$original = @"
loc_382F6:
pop edi
xor eax, eax
ACTION_CALL
call loc_755B4
"@
$replacement = @"
loc_382F6:
pop edi
push dword loc_10AAD8
call win_exit_game
"@
$original = $original.Replace("`r`n", "`n")
if (!$source.Contains($original)) { throw 'Expected game shutdown call is missing.' }
$source = $source.Replace($original, $replacement.Replace("`r`n", "`n"))
# Preserve the victory rating, then unwind the day loop to the main menu.
$original = @"
call loc_62EB4
mov eax, loc_EBAC0
ACTION_CALL
call loc_382AC
loc_4FC96:
"@
$replacement = @"
call loc_62EB4
mov eax, loc_EBAC0
HOST_HOOK HookEndingRating
mov byte [loc_93449], 0
ACTION_UNCONDITIONAL_JUMP
jmp near loc_4FD2E
loc_4FC96:
"@
$original = $original.Replace("`r`n", "`n")
if (!$source.Contains($original)) { throw 'Expected victory shutdown call is missing.' }
$source = "extern _HookEndingRating`n" + $source.Replace($original, $replacement.Replace("`r`n", "`n"))
[IO.File]::WriteAllText($path, $source, [Text.Encoding]::ASCII)
