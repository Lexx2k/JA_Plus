# Builds the game: regenerates the listing from JA.EXE with SR, applies the patches, assembles and
# links the host, then runs the hidden probe. Works from any current folder.
#   -NoProbe      stop after linking
#   -ListingOnly  stop after the patched listing (temp\out\ja.asm, seg01.inc, seg02.inc); CMake uses it
#   -AssembleTo   copy the Win32 object to this absolute path under the build lock, then stop
#   -Nasm         optional absolute path to the assembler (used by the portable Win32 build)
#   -Host win32   (default) the Win32/GDI host through build-host.cmd -> temp\out\ja-host.exe
#   -Host sdl     the SDL3 host through CMake (CMakeLists.txt) -> temp\out\cmake-sdl\Release\ja-host.exe
#   -SR <path>    the recompiler (default temp\out\sr\SR.exe)
#   -PrePatch <folder>  also keep the listing as it is before the patches there (seg01.inc, seg02.inc,
#                 ja.asm; build-llasm.ps1 translates the patches' changes to the llasm listing)
#   -Full         rebuild the listing and ja.obj even when the cache says they are unchanged
# The ja.obj cache (-Host win32 only): temp\out\ja.obj.key holds a hash of everything SR, the patches
# and NASM read (JA.EXE, SR.exe, nasm.exe, source\patches, source\listing, SR's x86-support, the
# steps between "#region cached-steps" and "#endregion" below, export-guest-labels.ps1,
# pack-data-lines.ps1 and the GUEST_LABEL names of the host C files). When it matches, SR, the
# patches and NASM are skipped and only the host is compiled and linked. -ListingOnly, -PrePatch and
# -Host sdl always make the listing.
param([switch]$NoProbe, [switch]$ListingOnly, [Alias('Host')][ValidateSet('win32', 'sdl')][string]$Backend = 'win32', [string]$SR = '', [string]$PrePatch = '', [switch]$Full,
      [string]$AssembleTo = '', [string]$Nasm = '')
$ErrorActionPreference = 'Stop'
if ($AssembleTo -and ($ListingOnly -or $Backend -ne 'win32')) { throw '-AssembleTo requires a Win32 object build.' }
# Paths of the tracked layout (docs\source-layout-plan.md).
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$out = Join-Path $root 'temp\out'
$patches = Join-Path $root 'source\patches'
$listingSrc = Join-Path $root 'source\listing'
$jaExe = if ($env:JA_EXE) { $env:JA_EXE } else { 'D:\Games\Jagged Alliance\JA.EXE' }
New-Item -ItemType Directory -Force -Path $out | Out-Null
# Every patch reads and rewrites the same generated listing. Hold the lock
# through assembly and linking so another build cannot replace it mid-patch.
$lockPath = Join-Path $out 'build.lock'
$lockWait = [Diagnostics.Stopwatch]::StartNew()
$waiting = $false
while ($true) {
    try {
        $buildLock = [IO.File]::Open($lockPath, 'OpenOrCreate', 'ReadWrite', 'None')
        break
    } catch [IO.IOException] {
        $errorCode = $_.Exception.HResult -band 0xffff
        if ($errorCode -notin 11, 32, 33) { throw }
        if ($lockWait.Elapsed.TotalMinutes -ge 5) { throw "Timed out waiting for the build at $out." }
        if (-not $waiting) {
            "Waiting for the other build at $out."
            $waiting = $true
        }
        Start-Sleep -Milliseconds 250
    }
}
$pushedLocation = $false
try {
Copy-Item -Path (Join-Path $listingSrc '*.sci') -Destination $out -Force   # SR reads its .sci files from the current folder
Push-Location -LiteralPath $out -ErrorAction Stop
$pushedLocation = $true
if (!$Nasm) { $Nasm = Join-Path $root 'source\third_party\nasm\nasm.exe' }
$support = Join-Path $root 'source\third_party\SR\SR\x86-support'
if (-not $SR) { $SR = Join-Path $out 'sr\SR.exe' }
$keyFile = Join-Path $out 'ja.obj.key'
$key = ''
if ($Backend -eq 'win32' -and -not $ListingOnly) {
    $sha = [Security.Cryptography.SHA256]::Create()
    $hashOf = { param($p) [Convert]::ToHexString($sha.ComputeHash([IO.File]::ReadAllBytes($p))) }
    $parts = [Collections.Generic.List[string]]::new()
    foreach ($file in $jaExe, $SR, $nasm, "$PSScriptRoot\export-guest-labels.ps1", "$PSScriptRoot\pack-data-lines.ps1") {
        if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { throw "Not found: $file" }
        $parts.Add("$(Split-Path -Leaf $file) $(& $hashOf $file)")
    }
    foreach ($dir in $patches, $listingSrc, $support) {
        foreach ($file in Get-ChildItem -LiteralPath $dir -File -Recurse | Sort-Object FullName) {
            $parts.Add("$($file.FullName.Substring($root.Length)) $(& $hashOf $file.FullName)")
        }
    }
    $self = [IO.File]::ReadAllText($PSCommandPath)
    $begin = $self.IndexOf("`n#region cached-steps")
    $end = $self.IndexOf("`n#endregion cached-steps")
    if ($begin -lt 0 -or $end -lt $begin) { throw 'cached-steps region not found in build-and-probe.ps1' }
    $parts.Add('steps ' + [Convert]::ToHexString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($self.Substring($begin, $end - $begin).Replace("`r`n", "`n")))))
    $parts.Add('labels ' + ((& "$PSScriptRoot\export-guest-labels.ps1" -NamesOnly) -join ','))
    $key = [Convert]::ToHexString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($parts -join "`n")))
}
$cached = $key -and -not $Full -and -not $PrePatch -and (Test-Path -LiteralPath 'ja.obj') -and
          (Test-Path -LiteralPath $keyFile) -and ([IO.File]::ReadAllText($keyFile).Trim() -eq $key)
if ($cached) {
    'Listing inputs unchanged: reusing temp\out\ja.obj (-Full rebuilds it).'
} else {
if ($key) { Remove-Item -LiteralPath $keyFile -ErrorAction SilentlyContinue }   # ja.obj is about to change
#region cached-steps
& $SR $jaExe ja.asm *> translate.log
if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath 'translate.log' -Tail 16; exit 1 }
$seg = Get-Content -LiteralPath 'seg01.inc' -Raw
$pattern = '(?im)^(\s*j(?:mp|a|ae|b|be|c|e|g|ge|l|le|na|nae|nb|nbe|nc|ne|ng|nge|nl|nle|no|np|ns|nz|o|p|pe|po|s|z)) short '
[regex]::Replace($seg, $pattern, '$1 ') | Set-Content -LiteralPath 'seg01.inc' -Encoding ascii -NoNewline
$path = Join-Path (Get-Location) 'seg01.inc'
$lines = [IO.File]::ReadAllLines($path)
$start = [Array]::IndexOf($lines, 'loc_85DF0:')
if ($start -lt 0) { throw 'Interrupt table label not found' }
for ($vector = 0; $vector -lt 256; ++$vector) {
    $slot = $start + 1 + $vector * 3
    $entry = $lines[$slot..($slot + 2)] -join ','
    $expected = if ($vector -eq 3) { 'db 204,db 144,db 195' } else { "db 205,db $vector,db 195" }
    if ($entry -ne $expected) { throw "Unexpected interrupt table entry $vector" }
    $lines[$slot] = 'db 15'
    $lines[$slot + 1] = 'db 11'
}
[IO.File]::WriteAllLines($path, $lines, [Text.Encoding]::ASCII)
# HOST_HOOK (source\listing\host-hooks.inc) for the patches
$asm = [IO.File]::ReadAllText((Join-Path (Get-Location) 'ja.asm'))
if (-not $asm.Contains("%include ""macros.inc""")) { throw 'macros.inc include not found in ja.asm' }
[IO.File]::WriteAllText((Join-Path (Get-Location) 'ja.asm'), $asm.Replace("%include ""macros.inc""", "%include ""macros.inc""`n%include ""host-hooks.inc"""), [Text.Encoding]::ASCII)
if ($PrePatch) {
    New-Item -ItemType Directory -Force -Path $PrePatch | Out-Null
    Copy-Item -LiteralPath 'seg01.inc', 'seg02.inc', 'ja.asm' -Destination $PrePatch -Force
}
& "$patches\patch-exit-confirmation.ps1"
& "$patches\patch-tactical-map.ps1"
& "$patches\patch-office-tooltip.ps1"
& "$patches\patch-loose-menu-art.ps1"
& "$patches\patch-menu-lifecycle.ps1"
& "$patches\patch-recipes.ps1"
& "$patches\patch-roster.ps1"
& "$patches\patch-items.ps1"
& "$patches\patch-features.ps1"
& "$patches\patch-pictures.ps1"
& "$patches\patch-ai.ps1"
& "$patches\patch-crouch-fire.ps1"
& "$patches\patch-speech.ps1"
& "$patches\patch-saves.ps1"
& "$patches\patch-voices.ps1"
& "$patches\patch-zoom.ps1"
& "$patches\patch-quirks.ps1"
& "$patches\patch-fixes.ps1"
& "$patches\patch-faces.ps1"
& "$patches\patch-weapons.ps1"
& "$patches\patch-tear-gas.ps1"
& "$patches\patch-scroll.ps1"
& "$patches\patch-group.ps1"
& "$patches\patch-archives.ps1"
& "$patches\patch-zoomflicker.ps1"
& "$patches\patch-edge-travel.ps1"
& "$patches\patch-relvoices.ps1"
& "$patches\patch-bullets.ps1"
& "$patches\patch-options.ps1"
& "$patches\patch-micky.ps1"
& "$patches\patch-round-stacks.ps1"
& "$patches\patch-inventory-keys.ps1"
& "$patches\patch-show-through.ps1"
& "$patches\patch-tree-visibility.ps1"
Add-Content -LiteralPath 'ja.asm' -Encoding ascii -Value 'global _guest_interrupt_table','_guest_interrupt_table equ loc_85DF0','global _guest_title_wait','_guest_title_wait equ loc_5BD11','global _guest_title_tick','_guest_title_tick equ loc_5BC4C','global _guest_keys','_guest_keys equ loc_9B64A','global _guest_key_read','_guest_key_read equ loc_9B69C','global _guest_key_write','_guest_key_write equ loc_9B69D','global _guest_key_count','_guest_key_count equ loc_9B69E','global _guest_intro_skip','_guest_intro_skip equ loc_95DC4','global _guest_mouse_event','_guest_mouse_event equ loc_337CA0','global _guest_mouse_left','_guest_mouse_left equ loc_337CA4','global _guest_mouse_x','_guest_mouse_x equ loc_337CB0','global _guest_mouse_y','_guest_mouse_y equ loc_337CB4','global _guest_tile_code','_guest_tile_code equ loc_A8C48'

Add-Content -LiteralPath 'ja.asm' -Encoding ascii -Value 'global _guest_map_player_starts','_guest_map_player_starts equ loc_95CD0'
& "$patches\patch-map-drops.ps1"
& "$patches\patch-map-enemy-count.ps1"
& "$patches\patch-map-enemy-equipment.ps1"
& "$patches\patch-map-redhawk-roster-ammo.ps1"
& "$patches\patch-enemy-launcher-ammo.ps1"
& "$patches\patch-enemy-payload.ps1"
& "$patches\patch-mortar-spotters.ps1"
& "$patches\patch-realtime.ps1"
& "$patches\patch-compress.ps1"
# patch-portrait-sight.ps1 is called by main's build but not committed there yet: run it when it is there
if (Test-Path -LiteralPath "$patches\patch-portrait-sight.ps1") { & "$patches\patch-portrait-sight.ps1" } else { Write-Warning 'patch-portrait-sight.ps1 is missing: built without it' }
& "$patches\patch-itemlook.ps1"
& "$patches\patch-portraitoverlay.ps1"
& "$patches\patch-portrait-grow.ps1"
& "$patches\patch-delay.ps1"
& "$patches\patch-idle-poll.ps1"
& "$patches\patch-autobandage.ps1"
& "$patches\patch-patient-duty.ps1"
& "$patches\patch-swap-mercs.ps1"
& "$patches\patch-sector-stash.ps1"
& "$patches\patch-custom-merc.ps1"
& "$patches\patch-expanded-roster.ps1"
& "$patches\patch-roster-base.ps1"
& "$patches\patch-expanded-roster-lists.ps1"
& "$patches\patch-expanded-roster-panels.ps1"
& "$patches\patch-options-screen.ps1"
& "$patches\patch-autoaim.ps1"
& "$patches\patch-sneak.ps1"
& "$patches\patch-version.ps1"
& "$patches\patch-keybindings.ps1"
& "$patches\patch-turn-sound.ps1"
& "$patches\patch-campaign-scripts.ps1"
Add-Content -LiteralPath 'ja.asm' -Encoding ascii -Value 'global _guest_map_supply_table','_guest_map_supply_table equ loc_95F96+2'
& "$PSScriptRoot\export-guest-labels.ps1" -Assembly (Join-Path (Get-Location) 'ja.asm')
if ($ListingOnly) { 'Listing finished (-ListingOnly).'; exit 0 }
# One "db" line per byte makes NASM slow (its time grows with the line count): pack them, same bytes.
& "$PSScriptRoot\pack-data-lines.ps1" -Path 'seg01.inc', 'seg02.inc'
if ($Backend -eq 'win32') {
    & $nasm -O1 -f win32 -I "$support/" -I "$listingSrc/" -o ja.obj ja.asm *> assemble.log
    if ($LASTEXITCODE -ne 0) { Select-String -LiteralPath 'assemble.log' -SimpleMatch 'error:' | Select-Object -First 8; exit 1 }
}
#endregion cached-steps
if ($key) { [IO.File]::WriteAllText($keyFile, $key) }
}
if ($AssembleTo) {
    Copy-Item -LiteralPath 'ja.obj' -Destination $AssembleTo -Force
    exit 0
}
if ($Backend -eq 'win32') {
    cmd /d /c (Join-Path $PSScriptRoot 'build-host.cmd') *> build-host.log
    if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath 'build-host.log' -Tail 20; exit 1 }
    $exe = Join-Path $out 'ja-host.exe'
} else {
    # The SDL host: CMake assembles the listing made above (JA_LISTING_EXTERNAL) and links
    # against SDL3 (temp\out\sdl3-x86 when present, otherwise wherever find_package finds it).
    $build = Join-Path $out 'cmake-sdl'
    $configure = @('-S', (Join-Path $root 'source'), '-B', $build, '-A', 'Win32', '-DJA_LISTING_EXTERNAL=ON')
    $sdl = Join-Path $out 'sdl3-x86'
    if (Test-Path -LiteralPath (Join-Path $sdl 'cmake\SDL3Config.cmake')) { $configure += "-DSDL3_DIR=$sdl\cmake" }
    & cmake @configure *> cmake-sdl-configure.log
    if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath 'cmake-sdl-configure.log' -Tail 20; exit 1 }
    & cmake --build $build --config Release *> cmake-sdl-build.log
    if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath 'cmake-sdl-build.log' -Tail 30; exit 1 }
    $exe = Join-Path $build 'Release\ja-host.exe'
}
if ($NoProbe) { 'Build finished; probe skipped (-NoProbe).'; exit 0 }
$disc = Join-Path $root 'temp\disc'
if (-not (Test-Path -LiteralPath (Join-Path $disc 'DAT\TILES0.DAT') -PathType Leaf)) {
    $image = 'D:\Games\Jagged Alliance\JA1.gog'
    $entries = tar -tf $image
    if ($LASTEXITCODE -ne 0) { throw 'Disc inventory failed.' }
    if ($entries | Where-Object { $_ -match '^[\\/]|^[A-Za-z]:|(?:^|[\\/])\.\.(?:[\\/]|$)' }) {
        throw 'Unexpected disc path.'
    }
    New-Item -ItemType Directory -Path $disc -Force | Out-Null
    tar -xf $image -C $disc
    if ($LASTEXITCODE -ne 0) { throw 'Disc extraction failed.' }
}
$env:JA_CD_ROOT = $disc
& "$PSScriptRoot\prepare-native-config.ps1"
$env:JA_SOUND_CFG = Join-Path $out 'sound-native.cfg'
$env:JA_MENU_ART_DIR = Join-Path $root 'game\data\menu'
$env:JA_HIDE_DISPLAY = '1'   # never show a game window during the probe
$env:JA_MUTE = '1'
$probe = Start-Process -FilePath $exe -WorkingDirectory 'D:\Games\Jagged Alliance' -RedirectStandardOutput stdout.log -RedirectStandardError startup.log -PassThru -WindowStyle Hidden
if (!$probe.WaitForExit(6500)) { $probe.Kill(); $probe.WaitForExit(); 'Probe exceeded 6.5 seconds' }
else { "Guest host exit code: $($probe.ExitCode)" }
Get-Content -LiteralPath 'startup.log' -Tail 65

} finally {
    if ($pushedLocation) { Pop-Location }
    $buildLock.Dispose()
}
