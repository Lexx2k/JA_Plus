# Tactical T switches full trees to stumps at their existing draw site. Shift+T keeps traversal.
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$ErrorActionPreference = 'Stop'
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")

function Swap([string]$needle, [string]$replacement) {
    $count = [regex]::Matches($script:source, [regex]::Escape($needle)).Count
    if ($count -ne 1) { throw "Tree visibility patch: expected one instance of $($needle.Trim()), found $count." }
    $script:source = $script:source.Replace($needle, $replacement)
}

$key = @'
loc_13EB7:
test byte [loc_9B6A1], 0x3
jnz tree_traversal
HOST_HOOK HookTreeViewToggle
jmp loc_1409B
tree_traversal:
'@
Swap "loc_13EB7:`nxor eax, eax`n" ($key + "`nxor eax, eax`n")

# loc_164BC draws the trunk and all three canopy pieces. Structures 39-41 are bushes.
$draw = @'
loc_164BC:
cmp byte [_guest_tree_stumps], 0
je tree_view_full
cmp eax, 42
jb tree_view_full
cmp eax, 54
ja tree_view_full
HOST_HOOK HookTreeStumpDraw
ret
tree_view_full:
'@
Swap "loc_164BC:`npush ecx`n" ($draw + "`npush ecx`n")

$externs = "extern _guest_tree_stumps`nextern _HookTreeViewToggle`nextern _HookTreeStumpDraw`n"
[IO.File]::WriteAllText($Path, $externs + $source, [Text.Encoding]::ASCII)
