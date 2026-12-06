[CmdletBinding()]
param(
    [string]$OutputPath
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
if (-not $OutputPath) {
    $OutputPath = Join-Path $root 'temp/release/JAPlus-Windows.zip'
}
$OutputPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputPath)

$runtimeFiles = @('game/japlus.exe', 'game/ADLMIDI.dll', 'readme.md')
# Use the Git inventory so local voice packs and other untracked overrides stay out.
$fileList = git -C $root ls-files -z -- game/data/
if ($LASTEXITCODE -ne 0) { throw 'Could not list the tracked game data.' }
$dataFiles = ($fileList -join "`n").Split([char]0, [StringSplitOptions]::RemoveEmptyEntries)
if ($dataFiles.Count -eq 0) { throw 'No tracked game data was found.' }

# The game edits settings.json during play. Start with the checked-in defaults.
$settingsJson = git -C $root show HEAD:game/settings.json
if ($LASTEXITCODE -ne 0) { throw 'Could not read the checked-in game settings.' }
$settings = ($settingsJson -join "`n") | ConvertFrom-Json -AsHashtable
$settings['gameFolder'] = ''
$settings.Remove('windowPlacement')

[void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($OutputPath))
$temporaryZip = "$OutputPath.$([guid]::NewGuid().ToString('N')).tmp"
try {
    $archive = [IO.Compression.ZipFile]::Open($temporaryZip, [IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($path in ($runtimeFiles + $dataFiles)) {
            $entryName = $path -creplace '^game/', ''
            [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                $archive, (Join-Path $root $path), $entryName)
        }

        $entry = $archive.CreateEntry('settings.json')
        $writer = [IO.StreamWriter]::new($entry.Open())
        try {
            $writer.WriteLine(($settings | ConvertTo-Json -Depth 100))
        } finally {
            $writer.Dispose()
        }
    } finally {
        $archive.Dispose()
    }

    [IO.File]::Move($temporaryZip, $OutputPath, $true)
} finally {
    [IO.File]::Delete($temporaryZip)
}

Write-Output "Created $OutputPath"
