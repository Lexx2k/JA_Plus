param(
    [string]$GameInstall,
    [string]$ElectronZip,
    [string]$OutputPath,
    [string]$BuildDirectory
)

$ErrorActionPreference = 'Stop'
$editorDir = Split-Path -Parent $PSScriptRoot
if (!$OutputPath) { $OutputPath = Join-Path $editorDir 'JA+ Editor.exe' }
$desktop = Join-Path $editorDir 'desktop'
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

# Keep the verified upstream archive separate from the embedded application.
if (!$BuildDirectory) { $BuildDirectory = Join-Path (Split-Path -Parent $editorDir) 'temp/editor-build' }
$null = New-Item -ItemType Directory -Force -Path $BuildDirectory
$archive = "electron-v$version-win32-x64.zip"
if (!$ElectronZip) {
    $ElectronZip = Join-Path $BuildDirectory $archive
    if (!(Test-Path -LiteralPath $ElectronZip)) {
        Invoke-WebRequest -UseBasicParsing -Uri "https://github.com/electron/electron/releases/download/v$version/$archive" -OutFile $ElectronZip
    }
}
# From the Electron release's SHASUMS256.txt. Update with package.json.
if ((Get-FileHash -LiteralPath $ElectronZip -Algorithm SHA256).Hash -ne 'f64c8a5a81d9b420b636fdba13e180f49d69f2198e1d86a8b01f858b17a9483c') {
    throw "The checksum for $archive does not match."
}

Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$bundle = Join-Path $BuildDirectory 'editor.zip'
Copy-Item -LiteralPath $ElectronZip -Destination $bundle -Force
$zip = [IO.Compression.ZipFile]::Open($bundle, [IO.Compression.ZipArchiveMode]::Update)
try {
    # Keep English Chromium strings, all libraries and both license files.
    foreach ($entry in @($zip.Entries)) {
        if ($entry.FullName -eq 'resources/default_app.asar' -or
            ($entry.FullName -like 'locales/*' -and $entry.FullName -ne 'locales/en-US.pak')) {
            $entry.Delete()
        }
    }

    function Add-EditorText($name, $value) {
        $writer = [IO.StreamWriter]::new($zip.CreateEntry("resources/app/$name").Open())
        try { $writer.Write($value) } finally { $writer.Dispose() }
    }
    Add-EditorText 'package.json' '{"name":"ja-editor","productName":"JA+ Editor","main":"desktop/windows-launcher.cjs"}'
    if ($GameInstall) {
        Add-EditorText 'desktop/editor-config.json' (@{ install = $GameInstall } | ConvertTo-Json)
    }

    # Never include extracted game data, node_modules or machine-specific settings.
    $files = @('desktop/dg-map-art.json', 'tools/asset-format.cjs', 'tools/extract.mjs',
        'tools/extract-faces.mjs', 'tools/game-roots.cjs', 'tools/voice-stringtable.mjs')
    $files += Get-ChildItem -LiteralPath (Join-Path $editorDir 'app') -File |
        Where-Object Extension -In '.js', '.css', '.html', '.ico' | ForEach-Object { "app/$($_.Name)" }
    $files += Get-ChildItem -LiteralPath $desktop -File -Filter '*.cjs' | ForEach-Object { "desktop/$($_.Name)" }
    foreach ($file in $files) {
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
            $zip, (Join-Path $editorDir $file), "resources/app/$file")
    }
} finally {
    $zip.Dispose()
}

$icon = Join-Path $editorDir 'app/ja-plus-editor.ico'
$source = Join-Path $desktop 'windows-launcher.cs'
$exe = Join-Path $BuildDirectory 'JA+ Editor.exe'
& $compiler /nologo /target:winexe /platform:x64 /reference:System.Windows.Forms.dll /reference:System.IO.Compression.dll /reference:System.IO.Compression.FileSystem.dll "/win32icon:$icon" "/resource:$bundle,editor.zip" "/out:$exe" $source
if ($LASTEXITCODE -ne 0) { throw 'The Windows launcher did not compile.' }
if ((Get-Item -LiteralPath $exe).Length -ge 100MB) { throw 'The Windows editor exceeds the GitHub file size limit.' }
Copy-Item -LiteralPath $exe -Destination $OutputPath -Force
Write-Output $OutputPath
