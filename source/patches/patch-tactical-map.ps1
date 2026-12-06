$path = Join-Path $PSScriptRoot '..\..\temp\out\seg01.inc'
$source = [IO.File]::ReadAllText($path).Replace("`r`n", "`n")
foreach ($label in 'loc_23C6A', 'loc_23E20') {
    $needle = "${label}:`nmov eax, [esp+0x14]`nmov al, [eax+0x7]"
    $replacement = "${label}:`nmov eax, [esp+0x14]`ntest eax, eax`njz near loc_23E51`nmov al, [eax+0x7]"
    if (!$source.Contains($needle)) { throw "Expected tactical map marker code missing at $label." }
    $source = $source.Replace($needle, $replacement)
}
[IO.File]::WriteAllText($path, $source, [Text.Encoding]::ASCII)
