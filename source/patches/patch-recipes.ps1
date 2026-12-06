# Lets the game use a larger recipe (item combination) list.
#
# The original list is 82 records of 4 bytes at loc_94AAA (item, item, result, kind) and both
# loops over it stop at 82. This points the game's code at guest_recipes, a 128-record array
# defined in host-mods.c, and raises both loop bounds. HostModsApply() copies the original 82
# records into it and adds the ones saved by the editor. 128 is the most the code allows: the
# record number is passed on as a signed byte (mov ebx,[esp-0x3] / sar ebx,0x18).
param([string]$Path = (Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'))
$source = [IO.File]::ReadAllText($Path).Replace("`r`n", "`n")

$fields = @{ 'loc_94AAA' = '_guest_recipes'; 'loc_94AAB' = '_guest_recipes+1'; 'loc_94AAC' = '_guest_recipes+2'; 'loc_94AAD' = '_guest_recipes+3' }
$found = 0
foreach ($label in $fields.Keys) {
    $found += ([regex]::Matches($source, [regex]::Escape($label) + '\]')).Count
    $source = $source.Replace($label + ']', $fields[$label] + ']')
}
if ($found -ne 10) { throw "Expected 10 recipe table references, found $found." }

$bounds = @(
    @("inc al`nloc_30255:`nxor edx, edx`nmov dl, al`ncmp edx, 0x52`n", "inc al`nloc_30255:`nxor edx, edx`nmov dl, al`ncmp edx, 0x80`n"),
    @("mov [esp], ecx`ncmp esi, 0x148`n", "mov [esp], ecx`ncmp esi, 0x200`n")
)
foreach ($pair in $bounds) {
    if (!$source.Contains($pair[0])) { throw 'Expected recipe loop bound missing.' }
    $source = $source.Replace($pair[0], $pair[1])
}
[IO.File]::WriteAllText($Path, "extern _guest_recipes`n" + $source, [Text.Encoding]::ASCII)
