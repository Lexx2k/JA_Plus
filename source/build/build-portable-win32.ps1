#requires -Version 7.2
# Native Win32 build with a checkout-local x64 LLVM-MinGW toolchain.
# Uses the same patch scripts, listing cache and source list as the Visual Studio build.
[CmdletBinding()]
param([string]$GameExe = $env:JA_EXE, [switch]$Full, [switch]$Probe)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../..").Path
$src = "$root/source/host"
$third = "$root/source/third_party"
$sr = "$third/SR/SR"
$dest = "$root/temp/out/portable"

function Find-GameExe {
    if ($GameExe) { return (Resolve-Path -LiteralPath $GameExe).Path }
    $folders = @($env:JA_INSTALL)
    $settings = "$root/game/settings.json"
    if (Test-Path -LiteralPath $settings) {
        $folder = (Get-Content -Raw -LiteralPath $settings | ConvertFrom-Json).gameFolder
        if ($folder) { $folders += [IO.Path]::GetFullPath($folder, (Resolve-Path "$root/game").Path) }
    }
    foreach ($drive in [IO.DriveInfo]::GetDrives()) {
        if ($drive.DriveType -eq 'Fixed') {
            $folders += "$($drive.Name)GOG Games\Jagged Alliance", "$($drive.Name)Games\Jagged Alliance"
        }
    }
    foreach ($folder in $folders) {
        if ($folder -and (Test-Path -LiteralPath "$folder/JA.EXE" -PathType Leaf)) {
            return (Resolve-Path -LiteralPath "$folder/JA.EXE").Path
        }
    }
    throw 'JA.EXE not found. Pass -GameExe with the full path to your English GOG 1.13 executable.'
}

function Build-Recompiler {
    Write-Host 'Building the SR recompiler'
    $sources = (Get-ChildItem "$sr/*.c", "$sr/udis86-1.6/libudis86/*.c").FullName
    $objects = $sources | ForEach-Object { [IO.Path]::GetFileNameWithoutExtension($_) + '.o' }
    Push-Location "$dest/sr"
    try {
        clang -O1 -Wno-everything "-I$sr/udis86-1.6" -c @sources
        if ($LASTEXITCODE) { throw 'SR compilation failed.' }
        # A stable timestamp keeps the listing cache valid between identical builds.
        clang++ -O1 -std=c++20 -static '-Wl,--no-insert-timestamp' "-I$sr/udis86-1.6" "$sr/container_helpers.cpp" @objects -o SR.exe
        if ($LASTEXITCODE) { throw 'SR link failed.' }
    } finally { Pop-Location }
}

function Build-Host {
    Write-Host 'Compiling the 32-bit Windows host'
    $sources = @(Get-Content "$PSScriptRoot/host-sources.txt" | Where-Object { $_ -match '\.c$' } | ForEach-Object { "$src/$_" })
    $sources += "$src/host-platform-win32.c", "$src/host-platform-os-win32.c"
    $sources += (Get-ChildItem "$third/lua/*.c").FullName
    $objects = $sources | ForEach-Object { [IO.Path]::GetFileNameWithoutExtension($_) + '.o' }
    $number = git -C $root rev-list --count HEAD
    if ($LASTEXITCODE) { throw 'Cannot determine Git build number.' }

    Push-Location $src
    try {
        i686-w64-mingw32-windres.exe japlus.rc -O coff -o "$dest/japlus.res"
        if ($LASTEXITCODE) { throw 'Resource compilation failed.' }
    } finally { Pop-Location }

    # Generate a matching x86 import library from the DLL shipped in this repository.
    $dll = "$root/game/ADLMIDI.dll"
    $exports = llvm-readobj --coff-exports $dll | ForEach-Object {
        if ($_ -match '^\s+Name: (\w+)$') { $Matches[1] }
    }
    if ($LASTEXITCODE -or !$exports) { throw "Cannot read exports from $dll" }
    @('LIBRARY ADLMIDI.dll', 'EXPORTS') + $exports | Set-Content -Encoding ascii adl.def
    i686-w64-mingw32-dlltool -d adl.def -l libadlmidi.a
    if ($LASTEXITCODE) { throw 'ADLMIDI import library generation failed.' }
    Copy-Item -LiteralPath $dll -Destination $dest -Force

    i686-w64-mingw32-clang -std=c11 -O1 -mstackrealign -fms-extensions -D_WIN32_WINNT=0x0A00 `
        "-DJA_BUILD_NUMBER=$number" "-I$third/libADLMIDI/include" -c @sources *> host.log
    if ($LASTEXITCODE) { Get-Content host.log -Tail 30; throw 'Host compilation failed. See host.log.' }

    $support = "$sr/x86-support"
    foreach ($asm in "$src/startup.asm", "$support/asm_int.asm", "$support/asm_inout.asm", "$support/asm_movmem.asm") {
        $name = [IO.Path]::GetFileNameWithoutExtension($asm)
        & $tools.Nasm -f win32 -o "$name.obj" $asm
        if ($LASTEXITCODE) { throw "Assembly failed for $asm" }
    }
    # Match the section attributes and image base from build-host.cmd.
    i686-w64-mingw32-clang -static -mwindows '-Wl,--image-base=0x10000000' `
        -Xlinker '--Xlink=/section:cseg01,ERW' -Xlinker '--Xlink=/safeseh:no' `
        @objects japlus.res startup.obj asm_int.obj asm_inout.obj asm_movmem.obj ja.obj libadlmidi.a `
        -luser32 -lgdi32 -lwinmm -lole32 -luuid -o ja-host.exe *> link.log
    if ($LASTEXITCODE) { Get-Content link.log -Tail 30; throw 'Win32 link failed. See link.log.' }
}

function Test-NativeStartup {
    $dir = "$dest/probe"
    New-Item -ItemType Directory -Force $dir | Out-Null
    '4500 close 0 0' | Set-Content -Encoding ascii "$dir/events.txt"
    $env:JA_INSTALL = Split-Path $env:JA_EXE
    $env:JA_DATA_DIR = "$root/game/data"
    $env:JA_SETTINGS_DIR = $dir
    $env:JA_WRITE_ROOT = $dir
    $env:JA_SAVE_LIBRARY = "$dir/saves"
    $env:JA_HIDE_DISPLAY = '1'
    $env:JA_LAUNCH_TEST = '1'
    $env:JA_MUTE = '1'
    $env:JA_VGA_CAPTURE = "$dir/test.bmp"
    $env:JA_CAPTURE_MS = '1300'
    $env:JA_PROBE_EVENTS = "$dir/events.txt"
    $start = [DateTime]::UtcNow
    $p = Start-Process -FilePath "$dest/ja-host.exe" -WorkingDirectory $dir -WindowStyle Hidden `
        -RedirectStandardOutput "$dir/stdout.log" -RedirectStandardError "$dir/startup.log" -PassThru
    if (!$p.WaitForExit(120000)) { $p.Kill(); $p.WaitForExit(); throw "Probe timed out. See $dir/startup.log" }
    if ($p.ExitCode -ne 0 -or !(Test-Path "$dir/test.bmp") -or (Get-Item "$dir/test.bmp").LastWriteTimeUtc -lt $start -or
        !(Select-String -Quiet -SimpleMatch 'Game window closed' -Path "$dir/startup.log")) {
        Get-Content "$dir/startup.log" -Tail 15
        throw "Native startup test failed. See $dir/startup.log"
    }
    Write-Host "Native startup passed. Frame saved in $dir/test.bmp"
}

$game = Find-GameExe
if ((Get-FileHash -LiteralPath $game -Algorithm SHA256).Hash -ne '93C51FF785D228C31837CD8048319A9A7E01E13E7CB06AF62C0BE61476559FE6') {
    throw "Expected English GOG JA.EXE 1.13. Check -GameExe. Found $game"
}
Write-Host "Using $game"
$tools = & "$PSScriptRoot/setup-build.ps1" -PassThru
New-Item -ItemType Directory -Force "$dest/sr" | Out-Null
$lock = [IO.File]::Open("$dest/build.lock", 'OpenOrCreate', 'ReadWrite', 'None')
$previous = @{}
foreach ($name in 'PATH','JA_EXE','JA_INSTALL','JA_DATA_DIR','JA_SETTINGS_DIR','JA_WRITE_ROOT','JA_SAVE_LIBRARY',
                  'JA_HIDE_DISPLAY','JA_LAUNCH_TEST','JA_MUTE','JA_VGA_CAPTURE','JA_CAPTURE_MS','JA_PROBE_EVENTS') {
    $previous[$name] = [Environment]::GetEnvironmentVariable($name)
}
Push-Location $dest
try {
    $env:PATH = "$($tools.Bin);$env:PATH"
    $env:JA_EXE = $game
    Build-Recompiler
    & "$PSScriptRoot/build-and-probe.ps1" -SR "$dest/sr/SR.exe" -Nasm $tools.Nasm -AssembleTo "$dest/ja.obj" -Full:$Full
    if ($LASTEXITCODE) { throw 'Guest generation failed.' }
    Build-Host
    if ($Probe) { Test-NativeStartup }
    Write-Host "Native build ready at $dest/ja-host.exe"
} finally {
    Pop-Location
    $lock.Dispose()
    foreach ($name in $previous.Keys) { [Environment]::SetEnvironmentVariable($name, $previous[$name]) }
}
