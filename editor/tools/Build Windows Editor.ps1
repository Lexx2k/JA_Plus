param(
    [string]$GameInstall
)

$ErrorActionPreference = 'Stop'
$editorDir = Split-Path -Parent $PSScriptRoot
$output = Join-Path $editorDir 'JA+ Editor.exe'
$desktop = Join-Path $editorDir 'desktop'
$runtime = Join-Path $desktop 'electron-runtime'
$package = Get-Content -Raw -LiteralPath (Join-Path $desktop 'package.json') | ConvertFrom-Json
$version = $package.devDependencies.electron
$compiler = Join-Path $env:SystemRoot 'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
if (!(Test-Path -LiteralPath $compiler -PathType Leaf)) {
    throw 'The Windows .NET Framework C# compiler is required to build the launcher.'
}

if ($GameInstall) {
    $GameInstall = (Resolve-Path -LiteralPath $GameInstall).ProviderPath
    if (!(Test-Path -LiteralPath (Join-Path $GameInstall 'JA.EXE') -PathType Leaf)) {
        throw "JA.EXE was not found in $GameInstall."
    }
}

if (Test-Path -LiteralPath $runtime) {
    $runtimeVersion = (Get-Content -Raw -LiteralPath (Join-Path $runtime 'version')).Trim()
    if ($runtimeVersion -ne $version) {
        throw "Move $runtime aside before installing Electron $version."
    }
} else {
    $archive = "electron-v$version-win32-x64.zip"
    $release = "https://github.com/electron/electron/releases/download/v$version"
    $stage = Join-Path (Join-Path (Split-Path -Parent $editorDir) 'temp') ("editor-build-" + [guid]::NewGuid())
    $null = New-Item -ItemType Directory -Path $stage
    $zip = Join-Path $stage $archive
    $stagedRuntime = Join-Path $stage 'runtime'
    $checksumFile = Join-Path $stage 'SHASUMS256.txt'
    Invoke-WebRequest -UseBasicParsing -Uri "$release/SHASUMS256.txt" -OutFile $checksumFile
    $pattern = '^([a-fA-F0-9]{64})\s+\*?' + [regex]::Escape($archive) + '$'
    $checksum = Select-String -LiteralPath $checksumFile -Pattern $pattern
    if (!$checksum) { throw "Electron published no checksum for $archive." }

    Invoke-WebRequest -UseBasicParsing -Uri "$release/$archive" -OutFile $zip
    if ((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne $checksum.Matches[0].Groups[1].Value) {
        throw "The checksum for $archive does not match."
    }
    Expand-Archive -LiteralPath $zip -DestinationPath $stagedRuntime
    Move-Item -LiteralPath $stagedRuntime -Destination $runtime
    Remove-Item -LiteralPath $zip, $checksumFile
    Remove-Item -LiteralPath $stage
}

$appDir = Join-Path $runtime 'resources/app'
$null = New-Item -ItemType Directory -Path $appDir -Force
Copy-Item -LiteralPath (Join-Path $desktop 'windows-launcher.cjs') -Destination $appDir
'{"name":"ja-editor","productName":"JA+ Editor","main":"windows-launcher.cjs"}' |
    Set-Content -LiteralPath (Join-Path $appDir 'package.json') -Encoding Ascii
if ($GameInstall) {
    @{ install = $GameInstall } | ConvertTo-Json |
        Set-Content -LiteralPath (Join-Path $appDir 'editor-config.json') -Encoding UTF8
}

$icon = Join-Path $editorDir 'app/ja-plus-editor.ico'
$runtimeExe = Join-Path $runtime 'JAPlusEditor.exe'
$iconTarget = $runtimeExe
if (!(Test-Path -LiteralPath $iconTarget)) {
    $iconTarget = Join-Path $runtime 'electron.exe'
    if (!(Test-Path -LiteralPath $iconTarget)) {
        $iconTarget = Join-Path $runtime 'JA+ Editor.exe'
    }
}
Add-Type -Path (Join-Path $desktop 'windows-icon.cs')
$temporaryExe = Join-Path $runtime ("editor-icon-$([guid]::NewGuid()).exe")
try {
    Copy-Item -LiteralPath $iconTarget -Destination $temporaryExe
    [EditorWindowsIcon]::Set($temporaryExe, $icon)
    Move-Item -LiteralPath $temporaryExe -Destination $runtimeExe -Force
    if ($iconTarget -ne $runtimeExe) {
        Remove-Item -LiteralPath $iconTarget -ErrorAction SilentlyContinue
    }
} finally {
    if (Test-Path -LiteralPath $temporaryExe) { Remove-Item -LiteralPath $temporaryExe }
}

$source = Join-Path $desktop 'windows-launcher.cs'
& $compiler /nologo /target:winexe /platform:x64 /reference:System.Windows.Forms.dll "/win32icon:$icon" "/out:$output" $source
if ($LASTEXITCODE -ne 0) { throw 'The Windows launcher did not compile.' }
Write-Output $output
