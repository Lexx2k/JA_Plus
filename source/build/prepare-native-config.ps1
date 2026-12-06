$ErrorActionPreference = 'Stop'
$config = [IO.File]::ReadAllBytes('D:\Games\Jagged Alliance\SOUND.CFG')
if ($config.Length -ne 82) {
    throw 'The installed sound configuration does not match the tested 82-byte layout.'
}
$config[64] = 9
$config[65] = 0
[Array]::Clear($config, 66, 14)
[Text.Encoding]::ASCII.GetBytes('mpu401.mdi').CopyTo($config, 66)
[IO.File]::WriteAllBytes((Join-Path $PSScriptRoot '..\..\temp\out\sound-native.cfg'), $config)
