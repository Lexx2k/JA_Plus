$ErrorActionPreference = 'Stop'
$config = [IO.File]::ReadAllBytes('D:\Games\Jagged Alliance\SOUND.CFG')
if ($config.Length -ne 82) {
    throw 'The installed sound configuration does not match the tested 82-byte layout.'
}
[Array]::Clear($config, 24, 16)
[Array]::Clear($config, 64, 16)
[IO.File]::WriteAllBytes((Join-Path $PSScriptRoot '..\..\temp\out\sound-zero.cfg'), $config)
