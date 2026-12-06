# Builds the game from SR's portable llasm output as a native 64-bit program (stage 3 of
# docs\portable-source-plan.md): SR (llasm output) translates JA.EXE with the llasm profile
# (source\llasm\profile), the listing gets the host's procedures and the patches, llasm.js
# (source\llasm\llasm.js, a Node port of SR's llasm converter) makes LLVM IR of it, clang compiles
# it, and it is linked with the full host built as 64-bit (source\host, host-llasm.c in place of
# startup.asm). Everything goes to temp\out-llasm; temp\out (the x86 build) is not touched.
#   -Unpatched     the game as SR translates it (no patch scripts), with stubs for what the host
#                  expects of the patches
#   -ReuseX86      take the patched x86 listing of the last run (temp\out-llasm\stage, x86-pre) as it is
#   -CheckpointIds diagnosis: every timer checkpoint stores its line number in seg01_code.llinc first;
#                  JA_CHECKPOINT_LOG=<from ns>,<to ns> logs them (host-llasm.c)
#   -NoProbe       stop after linking (default: a short hidden probe run, as build-and-probe.ps1)
#   -Target <triple>  compile the IR for another system and stop (aarch64-linux-gnu,
#                  arm64-apple-macos11, ...): no host, no link
#   -SR <path>     the recompiler built with OUTPUT_TYPE OUT_LLASM (default temp\out-llasm\sr\SR.exe,
#                  built from source\third_party\SR when missing)
#   -Backend sdl   the SDL3 host (host-platform-sdl.c) in place of the Win32 one -> ja-llasm-sdl.exe;
#                  SDL3 is built as 64-bit from source\third_party\SDL into temp\out-llasm\sdl3-x64 once
#   -HostOnly      only the host and the link, with the game code of the last run (ja-llasm.obj,
#                  host-hooks-llasm.c): for host changes, or the other backend
# Needs: JA.EXE (JA_EXE, default D:\Games\Jagged Alliance\JA.EXE), Node.js, clang (LLVM 17 or later),
# Visual Studio (x64 tools), CMake (libADLMIDI as 64-bit DLL; SDL3 for -Backend sdl).
param([switch]$Unpatched, [switch]$NoProbe, [switch]$ReuseX86, [switch]$CheckpointIds, [string]$Target = 'x86_64-pc-windows-msvc', [string]$SR = '',
      [ValidateSet('win32', 'sdl')][string]$Backend = 'win32', [switch]$HostOnly)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$out = Join-Path $root 'temp\out-llasm'
$llasmSrc = Join-Path $root 'source\llasm'
$hostSrc = Join-Path $root 'source\host'
$support = Join-Path $root 'source\third_party\SR\SR\llasm-support'
$jaExe = if ($env:JA_EXE) { $env:JA_EXE } else { 'D:\Games\Jagged Alliance\JA.EXE' }
$vcvars = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat'
New-Item -ItemType Directory -Force -Path $out | Out-Null

function Invoke-Vc([string]$command, [string]$log) {
    cmd /d /c "call `"$vcvars`" >nul && $command" *> $log
    if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath $log -Tail 25; throw "failed: $command (log $log)" }
}

if ($HostOnly) {
    foreach ($need in 'ja-llasm.obj', 'host-hooks-llasm.c', 'host-stubs-llasm.c') {
        if (-not (Test-Path -LiteralPath (Join-Path $out $need))) { throw "-HostOnly: $out\$need is missing (run a full build first)" }
    }
}
if (-not $HostOnly) {   # everything up to the host: the game code (not indented, to keep the history readable)

# ---- SR with llasm output --------------------------------------------------------------------
if (-not $SR) { $SR = Join-Path $out 'sr\SR.exe' }
if (-not (Test-Path -LiteralPath $SR)) {
    $srSrc = Join-Path $out 'sr-src'
    if (Test-Path -LiteralPath $srSrc) { Remove-Item -LiteralPath $srSrc -Recurse -Force }
    Copy-Item -LiteralPath (Join-Path $root 'source\third_party\SR\SR') -Destination $srSrc -Recurse
    $defs = Join-Path $srSrc 'SR_defs.h'
    $text = [IO.File]::ReadAllText($defs)
    if (-not $text.Contains('#define OUTPUT_TYPE  OUT_X86')) { throw 'SR_defs.h: OUTPUT_TYPE line not found' }
    [IO.File]::WriteAllText($defs, $text.Replace('#define OUTPUT_TYPE  OUT_X86', '#define OUTPUT_TYPE  OUT_LLASM'))
    $srOut = Split-Path -Parent $SR
    New-Item -ItemType Directory -Force -Path $srOut | Out-Null
    Invoke-Vc "cd /d `"$srOut`" && cl /nologo /O2 /W0 /D_CRT_SECURE_NO_WARNINGS /EHsc /std:c++20 /I`"$srSrc\udis86-1.6`" `"$srSrc\*.c`" `"$srSrc\udis86-1.6\libudis86\*.c`" `"$srSrc\*.cpp`" /Fe:SR.exe" (Join-Path $out 'build-sr.log')
}

# ---- the llasm listing -----------------------------------------------------------------------
$gen = Join-Path $out 'gen'
if (Test-Path -LiteralPath $gen) { Remove-Item -LiteralPath $gen -Recurse -Force }
New-Item -ItemType Directory -Force -Path $gen | Out-Null
Copy-Item -Path (Join-Path $llasmSrc 'profile\*.sci') -Destination $gen
Push-Location -LiteralPath $gen
try { & $SR $jaExe ja.llasm *> translate.log; $rc = $LASTEXITCODE } finally { Pop-Location }
if ($rc -ne 0 -or (Select-String -LiteralPath (Join-Path $gen 'translate.log') -Pattern '^Error' -Quiet)) {
    Get-Content -LiteralPath (Join-Path $gen 'translate.log') -Tail 16; throw 'SR (llasm) failed' }

# in\: what llasm.js reads. The patch scripts work on in\seg01_code.llinc, seg01_data.llinc,
# seg02_data.llinc and add declarations to in\patches.llinc.
$in = Join-Path $out 'in'
if (Test-Path -LiteralPath $in) { Remove-Item -LiteralPath $in -Recurse -Force }
New-Item -ItemType Directory -Force -Path $in | Out-Null
Copy-Item -Path (Join-Path $gen '*.llinc') -Destination $in
Copy-Item -Path (Join-Path $llasmSrc 'inc\*.llinc') -Destination $in
foreach ($file in Get-ChildItem -LiteralPath $in -Filter '*.llinc') {   # SR writes CRLF; the patches anchor on LF text
    [IO.File]::WriteAllText($file.FullName, [IO.File]::ReadAllText($file.FullName).Replace("`r`n", "`n"))
}
Set-Content -LiteralPath (Join-Path $in 'patches.llinc') -Encoding ascii -Value ';; declarations added by the patch scripts'
# llasm's daddr takes a plain name: the one "daddr (loc_93E80 + (2))" lies in code bytes after the
# jump table loc_5E4FC that SR copied into the constant code image; nothing reads it as data.
$data1 = Join-Path $in 'seg01_data.llinc'
$text = [IO.File]::ReadAllText($data1)
if (-not $text.Contains("`ndaddr (loc_93E80 + (2))`n")) { throw 'expected daddr (loc_93E80 + (2)) not found' }
$text = $text.Replace("`ndaddr (loc_93E80 + (2))`n", "`ndaddr loc_93E80`n")
if ($text -match '(?m)^daddr \(') { throw 'unexpected daddr with an offset' }
[IO.File]::WriteAllText($data1, $text)
# llasm.js resolves "define" while reading, so the defines (global aliases) come before the data
# segments; the host's procedures and the patches' declarations are included too.
$main = [IO.File]::ReadAllLines((Join-Path $gen 'ja.llasm'))
$includes = $main | Where-Object { $_ -match '^include (llasm|extern|macros)' }
$defines = $main | Where-Object { $_ -match '^define ' }
$rest = $main | Where-Object { $_ -notmatch '^define ' -and $_ -notmatch '^include (llasm|extern|macros)' }
[IO.File]::WriteAllLines((Join-Path $in 'ja.llasm'), [string[]](@($includes) + 'include hooks.llinc' + 'include patches.llinc' + @($defines) + @($rest) + 'include ja-host.llinc'))

# ---- patches -----------------------------------------------------------------------------------
# The patch scripts are written against the x86 listing. They run unchanged on a staged copy of the
# x86 listing pipeline (build-and-probe.ps1 -ListingOnly in temp\out-llasm\stage, so temp\out is not
# touched); port-patches.js then carries the changes between the listing before and after them over
# to the llasm listing (source\llasm\port-patches.js explains how).
$exports = [Collections.Generic.List[object]]::new()
function Add-Export([string]$name, [string]$label, [int]$offset = 0) { $exports.Add([pscustomobject]@{ Name = $name; Label = $label; Offset = $offset }) }
$ccalls = @(); $relocs = @()
if (-not $Unpatched) {
    $srX86 = Join-Path $out 'sr-x86\SR.exe'
    if (-not (Test-Path -LiteralPath $srX86)) {
        $srX86Dir = Split-Path -Parent $srX86
        New-Item -ItemType Directory -Force -Path $srX86Dir | Out-Null
        $srSrc = Join-Path $root 'source\third_party\SR\SR'
        Invoke-Vc "cd /d `"$srX86Dir`" && cl /nologo /O2 /W0 /D_CRT_SECURE_NO_WARNINGS /EHsc /std:c++20 /I`"$srSrc\udis86-1.6`" `"$srSrc\*.c`" `"$srSrc\udis86-1.6\libudis86\*.c`" `"$srSrc\*.cpp`" /Fe:SR.exe" (Join-Path $out 'build-sr-x86.log')
    }
    $stage = Join-Path $out 'stage'
    $prePatch = Join-Path $out 'x86-pre'
    if (-not $ReuseX86) {
    if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
    foreach ($dir in 'patches', 'build', 'listing', 'host') {
        New-Item -ItemType Directory -Force -Path (Join-Path $stage "source\$dir") | Out-Null
        Copy-Item -Path (Join-Path $root "source\$dir\*") -Destination (Join-Path $stage "source\$dir") -Recurse
    }
    & pwsh -NoProfile -File (Join-Path $stage 'source\build\build-and-probe.ps1') -ListingOnly -SR $srX86 -PrePatch $prePatch *> (Join-Path $out 'x86-listing.log')
    if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath (Join-Path $out 'x86-listing.log') -Tail 20; throw 'the staged x86 listing with the patches failed' }
    }
    & node (Join-Path $llasmSrc 'port-patches.js') $prePatch (Join-Path $stage 'temp\out') $in (Join-Path $out 'port-patches.txt')
    if ($LASTEXITCODE -ne 0) { throw 'port-patches.js failed (report: temp\out-llasm\port-patches.txt)' }
    foreach ($line in [IO.File]::ReadAllLines((Join-Path $in 'exports.txt'))) {
        if ($line -match '^(\S+) (\S+) (-?\d+)$') { Add-Export $Matches[1] $Matches[2] ([int]$Matches[3]) }
    }
    $ccalls = @([IO.File]::ReadAllLines((Join-Path $in 'ccalls.txt')) | Where-Object { $_ })
    $relocs = @([IO.File]::ReadAllLines((Join-Path $in 'relocs.txt')) | Where-Object { $_ })
} else {
    # the names the x86 build exports without patches (build-and-probe.ps1, export-guest-labels.ps1)
    foreach ($pair in @('guest_title_wait loc_5BD11', 'guest_title_tick loc_5BC4C', 'guest_keys loc_9B64A', 'guest_key_read loc_9B69C',
                        'guest_key_write loc_9B69D', 'guest_key_count loc_9B69E', 'guest_intro_skip loc_95DC4', 'guest_mouse_event loc_337CA0',
                        'guest_mouse_left loc_337CA4', 'guest_mouse_x loc_337CB0', 'guest_mouse_y loc_337CB4', 'guest_tile_code loc_A8C48',
                        'guest_map_player_starts loc_95CD0', 'guest_menu_sprites loc_22A4EF')) {
        $name, $label = $pair -split ' '; Add-Export $name $label }
    Add-Export 'guest_map_supply_table' 'loc_95F96' 2
    $guestLabels = Get-ChildItem -LiteralPath $hostSrc -Filter '*.c' | Select-String -Pattern '^\s*GUEST_LABEL\(\s*(loc_[0-9A-Fa-f]+)\s*\)' |
        ForEach-Object { $_.Matches[0].Groups[1].Value } | Sort-Object -Unique
    foreach ($label in $guestLabels) { Add-Export "gl_$label" $label }
}

# ---- hooks and C functions the listing calls: one wrapper each ----------------------------------------
$code = [IO.File]::ReadAllText((Join-Path $in 'seg01_code.llinc'))
$hooks = [regex]::Matches($code, '(?m)^\s*HOST_HOOK\s+(\w+)\s*$') | ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique
[IO.File]::WriteAllLines((Join-Path $in 'hooks.llinc'), [string[]](@(';; hook wrappers (build-llasm.ps1)') + @($hooks | ForEach-Object { "funcv ll_hook_$_ `$" })))
$hookC = @('/* Hook wrappers of the llasm build, generated by source\build\build-llasm.ps1 (host-llasm.c). */',
           '#include <stdint.h>', '#include "host-hook.h"', 'typedef struct _cpu _cpu;', 'void host_llasm_hook(_cpu *cpu, void (*hook)(HookRegs *r));',
           'uint32_t *host_llasm_stack(_cpu *cpu);', 'void host_llasm_set_eax(_cpu *cpu, uint32_t value);')
$hookC += $hooks | ForEach-Object { "void $_(HookRegs *r); void ll_hook_$_(_cpu *cpu) { host_llasm_hook(cpu, $_); }" }
# a C function the listing calls as cdecl ("call _HostX"): six arguments from the game's stack (more than
# any of them takes), the result in eax
$hookC += $ccalls | ForEach-Object { "uintptr_t $_(); void ll_ccall_$_(_cpu *cpu) { uint32_t *s = host_llasm_stack(cpu); host_llasm_set_eax(cpu, (uint32_t)$_((uintptr_t)s[0], (uintptr_t)s[1], (uintptr_t)s[2], (uintptr_t)s[3], (uintptr_t)s[4], (uintptr_t)s[5])); }" }
# C addresses in the patches' data (llasm's daddr cannot name them): filled in before the game starts
$hookC += $relocs | ForEach-Object { $r = $_ -split ' '; "extern unsigned char $($r[0])[], $($r[2])[];" } | Sort-Object -Unique
$hookC += 'void host_llasm_relocate(void)', '{'
$hookC += $relocs | ForEach-Object { $r = $_ -split ' '; "    *(uint32_t *)($($r[0]) + $($r[1])) = (uint32_t)(uintptr_t)$($r[2]);" }
$hookC += '}'
[IO.File]::WriteAllLines((Join-Path $out 'host-hooks-llasm.c'), [string[]]$hookC)

if ($CheckpointIds) {
    $lines = [IO.File]::ReadAllLines((Join-Path $in 'seg01_code.llinc'))
    $outLines = [Collections.Generic.List[string]]::new()
    for ($k = 0; $k -lt $lines.Count; $k++) { if ($lines[$k] -match '^ACTION_(UNCONDITIONAL_SHORT_JUMP_BACKWARD|UNCONDITIONAL_JUMP|LOOP_BACKWARD|CONDITIONAL_JUMP_BACKWARD|OPTIMIZED_CONDITIONAL_JUMP_BACKWARD|CALL)$') { $outLines.Add("store $($k + 1), ja_checkpoint_id, 4") }; $outLines.Add($lines[$k]) }
    [IO.File]::WriteAllText((Join-Path $in 'seg01_code.llinc'), ($outLines -join "`n") + "`n")
    Add-Content -LiteralPath (Join-Path $in 'patches.llinc') -Value 'extern ja_checkpoint_id'
    $code = [IO.File]::ReadAllText((Join-Path $in 'seg01_code.llinc'))
}

# ---- exports: names the host C files use for labels and data of the listing -------------------------
# As the x86 build's "global _x" / "_x equ label+offset" lines: here LLVM aliases appended to the IR.
# Data labels become "dlabel ... global" so that they keep their names; procedures are named by their
# define (global_aliases.sci) where they have one.
$defineMap = @{}
foreach ($line in $defines) { $parts = $line -split '\s+'; $defineMap[$parts[1]] = $parts[2] }
foreach ($line in [IO.File]::ReadAllLines((Join-Path $llasmSrc 'profile\external_procedures.sci'))) {   # the routines ja-host.llinc stands in for
    if ($line -match '^(loc_[0-9A-F]+),(\w+)') { $defineMap[$Matches[1]] = $Matches[2] }
}
$procs = [Collections.Generic.HashSet[string]]::new()
foreach ($m in [regex]::Matches($code, '(?m)^proc (\S+)')) { [void]$procs.Add($m.Groups[1].Value) }
foreach ($m in [regex]::Matches([IO.File]::ReadAllText((Join-Path $llasmSrc 'inc\ja-host.llinc')), '(?m)^HOST_THUNK (\S+)')) { [void]$procs.Add($m.Groups[1].Value) }
$dataFiles = @('seg01_data.llinc', 'seg02_data.llinc', 'patches.llinc') | ForEach-Object { Join-Path $in $_ }
$dataText = @{}
foreach ($f in $dataFiles) { $dataText[$f] = "`n" + [IO.File]::ReadAllText($f).Replace("`r`n", "`n") }   # a newline before the first line, taken off below
$codeChanged = $false
$aliases = [Collections.Generic.List[string]]::new()
$missing = [Collections.Generic.List[string]]::new()
foreach ($e in $exports) {
    $symbol = if ($defineMap.ContainsKey($e.Label)) { $defineMap[$e.Label] } else { $e.Label }
    if ($procs.Contains($symbol)) {
        if ($e.Offset) { throw "export $($e.Name): offset into a procedure" }
        if ($e.Name -ne $symbol) { $aliases.Add("@$($e.Name) = alias void (ptr), ptr @$symbol") }
        elseif ($code.Contains("`nproc $symbol`n")) { $code = $code.Replace("`nproc $symbol`n", "`nproc $symbol global c_ll_$symbol`n"); $codeChanged = $true }   # the procedure's own symbol, made visible
        continue
    }
    $found = $false
    foreach ($f in $dataFiles) {
        $t = $dataText[$f]
        if ($t.Contains("`ndlabel $symbol`n")) { $dataText[$f] = $t.Replace("`ndlabel $symbol`n", "`ndlabel $symbol global`n"); $found = $true }
        elseif ($t.Contains("`ndlabel $symbol global`n")) { $found = $true }
    }
    if (-not $found) { $missing.Add($e.Name); continue }
    if ($e.Name -ne $symbol -or $e.Offset) { $aliases.Add("@$($e.Name) = alias i8, getelementptr (i8, ptr @$symbol, i64 $($e.Offset))") }
}
foreach ($f in $dataFiles) { [IO.File]::WriteAllText($f, $dataText[$f].Substring(1)) }
if ($codeChanged) { [IO.File]::WriteAllText((Join-Path $in 'seg01_code.llinc'), $code) }
if ($missing.Count) {
    if (-not $Unpatched) { throw "exports not in the listing: $($missing -join ' ')" }
    "Exports not in the listing (stubs in -Unpatched): $($missing -join ' ')"
}
# ---- llasm.js and clang -------------------------------------------------------------------------
Push-Location -LiteralPath $out
try {
    & node --max-old-space-size=8192 (Join-Path $llasmSrc 'llasm.js') -m64 -inline-idiv -I in -I $support in\ja.llasm -o ja.ll *> llasm.log
    if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath 'llasm.log' -Tail 20; throw 'llasm.js failed' }
    # The game's segments 4096-aligned, as the x86 build's sections: the game's code depends on
    # addresses modulo small powers of two (memset aligns to 32 bytes, buffers are rounded to 256),
    # and the timer checkpoints it passes in such loops must be the same in both builds.
    $ll = Join-Path $out 'ja.ll'
    $reader = [IO.StreamReader]::new($ll); $writer = [IO.StreamWriter]::new("$ll.tmp", $false, [Text.Encoding]::Latin1); $writer.NewLine = "`n"
    try {
        while ($null -ne ($line = $reader.ReadLine())) {
            if ($line -match '^@(cseg01|dseg02|pseg) = ' -and $line.EndsWith('}>, align 4')) { $line = $line.Substring(0, $line.Length - 1) + '4096' }
            # The cpu block (the guest's registers) is noalias: the game's memory accesses (inttoptr of
            # guest addresses) never reach it, so LLVM may keep registers in host registers across
            # them instead of reloading them after every store. The one external call that reads the
            # block without being given it, the timer checkpoint, gets it as an argument
            # (SR_CheckTimer_cpu, host-llasm.c), so the registers are in the block when it runs.
            # internal instead of private: the same code, but the functions keep their names as local
            # symbols, so the linker map lists them (JA_PROFILE, profile-report.js).
            elseif ($line.StartsWith('define ') -and $line.Contains('(%_cpu* %cpu')) { $line = $line.Replace('(%_cpu* %cpu', '(%_cpu* noalias %cpu'); if ($line.StartsWith('define private ')) { $line = 'define internal ' + $line.Substring(15) } }
            elseif ($line.Contains('call void @SR_CheckTimer()')) { $line = $line.Replace('call void @SR_CheckTimer()', 'call void @SR_CheckTimer_cpu(%_cpu* %cpu)') }
            elseif ($line -eq 'declare ccc void @SR_CheckTimer() nounwind') { $writer.WriteLine($line); $line = 'declare ccc void @SR_CheckTimer_cpu(%_cpu*) nounwind' }
            $writer.WriteLine($line)
        }
        $writer.WriteLine(''); $writer.WriteLine('; exports for the host (build-llasm.ps1)')
        foreach ($a in $aliases) { $writer.WriteLine($a) }
    } finally { $reader.Dispose(); $writer.Dispose() }
    Move-Item -LiteralPath "$ll.tmp" -Destination $ll -Force
    $obj = if ($Target -eq 'x86_64-pc-windows-msvc') { 'ja-llasm.obj' } else { "ja-llasm-$Target.o" }
    & clang -Wno-override-module "--target=$Target" -O2 -c ja.ll -o $obj *> clang.log
    if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath 'clang.log' -Tail 20; throw 'clang failed' }
} finally { Pop-Location }
if ($Target -ne 'x86_64-pc-windows-msvc') { "Compiled for $Target -> $out\$obj (no host, not linked)"; exit 0 }
}   # not -HostOnly

# ---- libADLMIDI (64-bit) -------------------------------------------------------------------------
$adl = Join-Path $out 'adlmidi'
if (-not (Test-Path -LiteralPath (Join-Path $adl 'Release\ADLMIDI.lib'))) {
    & cmake -S (Join-Path $root 'source\third_party\libADLMIDI') -B $adl -A x64 -DlibADLMIDI_SHARED=ON -DlibADLMIDI_STATIC=OFF -DUSE_DOSBOX_EMULATOR=OFF -DUSE_ESFMU_EMULATOR=OFF -DUSE_JAVA_EMULATOR=OFF -DUSE_MAME_EMULATOR=OFF -DUSE_OPAL_EMULATOR=OFF *> (Join-Path $out 'adlmidi-configure.log')
    if ($LASTEXITCODE -ne 0) { throw 'libADLMIDI configure failed' }
    & cmake --build $adl --config Release *> (Join-Path $out 'adlmidi-build.log')
    if ($LASTEXITCODE -ne 0) { throw 'libADLMIDI build failed' }
}

# ---- SDL3 (64-bit), for -Backend sdl -------------------------------------------------------------
$sdlDir = Join-Path $out 'sdl3-x64'
if ($Backend -eq 'sdl' -and -not (Test-Path -LiteralPath (Join-Path $sdlDir 'lib\SDL3.lib'))) {
    $sdlBuild = Join-Path $out 'sdl3-build'
    & cmake -S (Join-Path $root 'source\third_party\SDL') -B $sdlBuild -A x64 -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF "-DCMAKE_INSTALL_PREFIX=$sdlDir" *> (Join-Path $out 'sdl3-configure.log')
    if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath (Join-Path $out 'sdl3-configure.log') -Tail 20; throw 'SDL3 configure failed' }
    & cmake --build $sdlBuild --config Release *> (Join-Path $out 'sdl3-build.log')
    if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath (Join-Path $out 'sdl3-build.log') -Tail 20; throw 'SDL3 build failed' }
    & cmake --install $sdlBuild --config Release *> (Join-Path $out 'sdl3-install.log')
    if ($LASTEXITCODE -ne 0) { throw 'SDL3 install failed' }
}

# ---- the host (64-bit) and the link ----------------------------------------------------------------
if (-not $HostOnly) {   # -HostOnly keeps the stubs of the last full run
$stubs = @('/* Stubs of the unpatched llasm build (build-llasm.ps1 -Unpatched): what the host expects of the patches. */')
if ($Unpatched) {
    $patchGlobals = 'guest_ai_checkpoint guest_saves_checkpoint guest_zoom_vars guest_zoom_geo guest_zoom_normal guest_opt_scroll_entry group_zoom_unscale ' +
        'guest_itemlook_zoom_geometry guest_itemlook_zoom_scale guest_itemlook_zoom_lw guest_itemlook_zoom_lh guest_itemlook_zoom_ow guest_itemlook_zoom_oh ' +
        'guest_itemlook_zoom_ox guest_itemlook_zoom_oy guest_itemlook_zoom_fw guest_itemlook_zoom_fh guest_pov_zoom_n_left guest_pov_zoom_n_top guest_pov_zoom_n_w ' +
        'guest_pov_zoom_n_h guest_pov_zoom_n_cols guest_pov_zoom_n_rows guest_pov_zoom_eff guest_pov_zoom_resize GuestBandageFindTile GuestBandageWalk ' +
        'GuestBandageMoving GuestBandageKit GuestBandageTreat GuestBandageStop GuestBandageAidTick GuestBandageFindSwapTile GuestBandageSwap ' +
        'GuestStashSlotAllowed GuestStashEquipmentChanged GuestStashDropCell GuestStashCanReach'
    foreach ($name in @($patchGlobals -split ' ') + @($missing)) { $stubs += "unsigned char $name[64];" }
}
[IO.File]::WriteAllLines((Join-Path $out 'host-stubs-llasm.c'), [string[]]$stubs)
}
$hostFiles = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'host-sources.txt')
$hostFiles += Get-ChildItem (Join-Path $root 'source\third_party\lua') -Filter '*.c' |
    ForEach-Object { "..\third_party\lua\$($_.Name)" }
$platformSource = 'host-platform-win32.c'
$exeName = 'ja-llasm.exe'; $backendLibs = 'gdi32.lib winmm.lib'; $backendInclude = ''
if ($Backend -eq 'sdl') {
    $platformSource = 'host-platform-sdl.c'
    $exeName = 'ja-llasm-sdl.exe'; $backendLibs = "`"$sdlDir\lib\SDL3.lib`""; $backendInclude = "/I`"$sdlDir\include`""
}
$objDir = Join-Path $out $(if ($Backend -eq 'sdl') { 'obj-sdl' } else { 'obj' })
if (Test-Path -LiteralPath $objDir) { Remove-Item -LiteralPath $objDir -Recurse -Force }
New-Item -ItemType Directory -Force -Path $objDir | Out-Null
$jabuild = (git -C $root rev-list --count HEAD 2>$null); if (-not $jabuild) { $jabuild = 0 }
$cflags = "/nologo /DJA_LLASM=1 /DJA_BUILD_NUMBER=$jabuild /D_CRT_SECURE_NO_WARNINGS /wd4005 /W3 /O2 /MT /std:c11"
$hostList = ($hostFiles + $platformSource + 'host-platform-os-win32.c' + 'host-llasm.c' | ForEach-Object { "`"$hostSrc\$_`"" }) -join ' '
$supportList = ('llasm_cmps.c llasm_divide.c llasm_float.c llasm_inout.c llasm_movmem.c llasm_movs.c llasm_pushx.c llasm_scas.c llasm_stos.c' -split ' ' |
    ForEach-Object { "`"$support\$_`"" }) -join ' '
Invoke-Vc ("cd /d `"$objDir`" && cl $cflags /I`"$root\source\third_party\libADLMIDI\include`" $backendInclude /I`"$support`" /c $hostList " +
           "`"$out\host-hooks-llasm.c`" `"$out\host-stubs-llasm.c`" /I`"$hostSrc`" && cl /nologo /W1 /O2 /MT /std:c11 /D_CRT_SECURE_NO_WARNINGS /I`"$support`" /c $supportList && " +
           "rc /nologo /fo japlus.res `"$hostSrc\japlus.rc`"") (Join-Path $out 'build-host.log')
$objects = (Get-ChildItem -LiteralPath $objDir -Filter '*.obj' | ForEach-Object { "`"$($_.FullName)`"" }) -join ' '
Invoke-Vc ("cd /d `"$out`" && link /nologo /machine:x64 /subsystem:windows /entry:mainCRTStartup /base:0x10000000 /fixed /dynamicbase:no /largeaddressaware:no " +
           "/map:$([IO.Path]::ChangeExtension($exeName, '.map')) /out:$exeName $objects `"$objDir\japlus.res`" ja-llasm.obj user32.lib shell32.lib advapi32.lib ole32.lib uuid.lib $backendLibs `"$adl\Release\ADLMIDI.lib`"") (Join-Path $out 'link.log')
Copy-Item -LiteralPath (Join-Path $adl 'Release\ADLMIDI.dll') -Destination $out -Force
if ($Backend -eq 'sdl') { Copy-Item -LiteralPath (Join-Path $sdlDir 'bin\SDL3.dll') -Destination $out -Force }
"Linked $out\$exeName"
if ($NoProbe) { exit 0 }

# ---- a short hidden probe (as build-and-probe.ps1) -------------------------------------------------
$env:JA_CD_ROOT = Join-Path $root 'temp\disc'
$env:JA_SOUND_CFG = Join-Path $root 'temp\out\sound-native.cfg'
$env:JA_MENU_ART_DIR = Join-Path $root 'game\data\menu'
$env:JA_HIDE_DISPLAY = '1'
$env:JA_MUTE = '1'
$probe = Start-Process -FilePath (Join-Path $out $exeName) -WorkingDirectory 'D:\Games\Jagged Alliance' -RedirectStandardOutput (Join-Path $out 'stdout.log') -RedirectStandardError (Join-Path $out 'startup.log') -PassThru -WindowStyle Hidden
if (!$probe.WaitForExit(6500)) { $probe.Kill(); $probe.WaitForExit(); 'Probe exceeded 6.5 seconds' } else { "Exit code: $($probe.ExitCode)" }
Get-Content -LiteralPath (Join-Path $out 'startup.log') -Tail 30
