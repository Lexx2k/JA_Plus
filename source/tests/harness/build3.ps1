# Verification build that follows the project's current build-host.cmd (its source list changes).
# Everything is written into this folder: a patched copy of seg01.inc is assembled in .\asm and
# linked with freshly compiled host objects into .\ja-host-check.exe.
#   build3.ps1 [-HostMods <path to an alternative host-mods.c>] [-Patches <extra patch scripts>]
param([string]$HostMods = '', [string[]]$Patches = @())
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
$src = Join-Path $root 'temp\out'               # the patched listing (seg01.inc, ja.asm) of the last build
$patchDir = Join-Path $root 'source\patches'
$hostDir = Join-Path $root 'source\host'
$out = Join-Path $PSScriptRoot 'asm'
New-Item -ItemType Directory -Force $out | Out-Null
Copy-Item "$src\ja.asm", "$src\seg01.inc" $out -Force
$listing = Join-Path $out 'seg01.inc'
$marks = [ordered]@{ 'patch-recipes.ps1' = '_guest_recipes'; 'patch-roster.ps1' = '_guest_profiles'; 'patch-items.ps1' = '_guest_items'; 'patch-features.ps1' = 'MINESENSE'; 'patch-pictures.ps1' = '_guest_pic_ptr'; 'patch-ai.ps1' = '_guest_ai_enhanced' }
foreach ($name in $marks.Keys) {
    if (-not (Select-String -Path $listing -Pattern $marks[$name] -SimpleMatch -Quiet)) { & "$patchDir\$name" -Path $listing; "applied $name" }
}
foreach ($patch in $Patches) { & $patch -Path $listing; "applied $patch" }
Push-Location $out
& "$root\source\third_party\nasm\nasm.exe" -O1 -f win32 -I "$root\source\third_party\SR\SR\x86-support/" -I "$src/" -I "$root\source\listing/" -o ja.obj ja.asm *> assemble.log
$code = $LASTEXITCODE
Pop-Location
if ($code -ne 0) { Select-String -Path "$out\assemble.log" -Pattern 'error' | Select-Object -First 10 | ForEach-Object { $_.Line }; exit 1 }

$lines = Get-Content "$root\source\build\build-host.cmd"
$cl = @($lines | Where-Object { $_ -match '^cl ' })[0]
$link = @($lines | Where-Object { $_ -match '^link ' })[0]
$cl = $cl -replace '%adlmidi%', "$root\source\third_party\libADLMIDI" -replace ' /Fo"%out%\\\\"', ''
$link = $link -replace '%adlmidilib%', "$root\temp\out\adlmidi\Release"
$sources = ($cl -split ' /c ', 2)[1].Trim() -split '\s+'
$compile = ($cl -split ' /c ', 2)[0] + " /Fo`"$out\\`" /c " + (($sources | ForEach-Object { if ($HostMods -and $_ -eq 'host-mods.c') { "`"$HostMods`"" } else { $_ } }) -join ' ')
$objects = @($sources | ForEach-Object { [IO.Path]::ChangeExtension($_, '.obj') }) + 'ja.obj'
$linkLine = $link -replace '/map:\S+', '' -replace '/out:\S+', "/out:`"$PSScriptRoot\ja-host-check.exe`""
foreach ($o in $objects) { $linkLine = $linkLine -replace ("(?<=\s)" + [regex]::Escape($o) + "(?=\s)"), "`"$out\$o`"" }
$linkLine = [regex]::Replace($linkLine, '(?<=\s)([\w-]+\.(?:obj|res))(?=\s)', { param($m) '"' + $root + '\temp\out\' + $m.Groups[1].Value + '"' })   # startup.obj, asm_*.obj, japlus.res of the last build
$script = "@echo off`r`ncall `"C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvarsamd64_x86.bat`" >nul 2>nul`r`ncd /d `"$hostDir`"`r`n$compile >nul`r`nif errorlevel 1 exit /b 1`r`n$linkLine`r`nexit /b %errorlevel%`r`n"
Set-Content -Path "$PSScriptRoot\link-step.cmd" -Value $script -Encoding ascii
cmd /d /c "$PSScriptRoot\link-step.cmd" 2>&1 | Select-Object -Last 8
"build exit $LASTEXITCODE"
exit $LASTEXITCODE
