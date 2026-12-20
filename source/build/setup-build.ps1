#requires -Version 7.2
# Prepare the portable Win32 build. Downloads stay in this checkout, under temp/.
[CmdletBinding()]
param([switch]$PassThru)
$ErrorActionPreference = 'Stop'
if (!$IsWindows -or [Runtime.InteropServices.RuntimeInformation]::OSArchitecture -ne 'X64') {
    throw 'The portable compiler requires x64 Windows.'
}
$root = (Resolve-Path "$PSScriptRoot/../..").Path
$tools = Join-Path $root 'temp/native-tools'
New-Item -ItemType Directory -Force $tools | Out-Null

function Install-Archive([string]$Url, [string]$Sha256, [string]$Folder, [string]$Binary) {
    $target = Join-Path $tools $Folder
    $stamp = "$target/.verified-$Sha256"
    if ((Test-Path -LiteralPath $stamp) -and (Test-Path -LiteralPath "$target/$Binary" -PathType Leaf)) { return }
    # Keep a verified archive available if extraction is interrupted.
    $zip = "$tools/$Folder.zip"
    if (!(Test-Path -LiteralPath $zip) -or (Get-FileHash -LiteralPath $zip).Hash -ne $Sha256) {
        Write-Host "Downloading $Url"
        curl.exe --fail --silent --show-error --location --retry 2 --output $zip $Url
        if ($LASTEXITCODE) { throw "Download failed for $Folder" }
        if ((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne $Sha256) {
            throw "SHA-256 mismatch for $Folder. No tools were installed from this archive."
        }
    }
    tar.exe -xf $zip -C $tools
    if ($LASTEXITCODE -or !(Test-Path -LiteralPath "$target/$Binary" -PathType Leaf)) {
        throw "Unexpected archive layout for $Folder"
    }
    Set-Content -LiteralPath $stamp -Value $Url
}

# Use the revisions recorded in the superproject. Never force-checkout a dirty submodule.
git -C $root submodule update --init --checkout -- source/third_party/SR source/third_party/libADLMIDI | Out-Host
if ($LASTEXITCODE) { throw 'Submodule setup failed. Use a Git clone and check for local changes.' }

$llvm = 'llvm-mingw-20261215-ucrt-x86_64'
$nasm = 'nasm-3.02'
Install-Archive -Folder $llvm -Binary 'bin/i686-w64-mingw32-clang.exe' `
    -Url "https://github.com/mstorsjo/llvm-mingw/releases/download/20261215/$llvm.zip" `
    -Sha256 '3a8a99a53ba23f48e8f9c41214e3170a97aeb1b0b7d9dd2eb4e2c514669a2797'
Install-Archive -Folder $nasm -Binary 'nasm.exe' `
    -Url "https://www.nasm.us/pub/nasm/releasebuilds/3.02/win64/$nasm-win64.zip" `
    -Sha256 '161d0bfaff53c2f9e9f3e69fd0672323ebabafd1268976a5cec11be92a19aee7'

if ($PassThru) {
    [pscustomobject]@{ Bin = "$tools/$llvm/bin"; Nasm = "$tools/$nasm/nasm.exe" }
} else {
    Write-Host "Portable build tools ready in $tools"
}
