# Dev installer: copies the built plugin into a Notepad++ installation.
# Usage:
#   scripts/dev_install.ps1                                        # per-user (%APPDATA%)
#   scripts/dev_install.ps1 -Npp "C:\Program Files\Notepad++" -Arch x64 -Config Debug
param(
    [string]$Npp = "",
    [ValidateSet("x64", "x86")]
    [string]$Arch = "x64",
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Debug",
    [switch]$KeepOld
)

$ErrorActionPreference = "Stop"

# Locate the built DLL (VS generator puts it under the config subdir).
$root = Split-Path -Parent $PSScriptRoot
$dll = Join-Path $root "build\win-$Arch-$Config\MarkdownNative.dll"
if (-not (Test-Path $dll)) {
    $dll = Join-Path $root "build\win-$Arch-$Config\$Config\MarkdownNative.dll"
}
if (-not (Test-Path $dll)) {
    Write-Error "MarkdownNative.dll not found. Build first: cmake --build --preset win-$Arch-$Config. Looked in build\win-$Arch-$Config\."
}

# Decide destination: explicit -Npp path, else per-user plugins dir.
if ($Npp -ne "") {
    if (-not (Test-Path (Join-Path $Npp "notepad++.exe"))) {
        Write-Error "notepad++.exe not found in '$Npp'."
    }
    $dest = Join-Path $Npp "plugins\MarkdownNative"
} else {
    $dest = Join-Path $env:APPDATA "Notepad++\plugins\MarkdownNative"
}

# Notepad++ must be closed (DLLs are locked while running).
$nppProc = Get-Process notepad++ -ErrorAction SilentlyContinue
if ($nppProc) {
    Write-Error "Notepad++ is running. Close it first (DLLs are locked)."
}

New-Item -ItemType Directory -Force -Path $dest | Out-Null
Copy-Item $dll -Destination (Join-Path $dest "MarkdownNative.dll") -Force

# WebView2Loader.dll: copy from third_party when present.
$loader = Join-Path $root "third_party\webview2\loader\$Arch\WebView2Loader.dll"
if (Test-Path $loader) {
    Copy-Item $loader -Destination (Join-Path $dest "WebView2Loader.dll") -Force
    Write-Host "WebView2Loader.dll ($Arch) installed."
} else {
    Write-Warning "WebView2Loader.dll not vendored ($loader) - preview panel will show a fallback message."
}

# Preview bundle (M1+) when built.
$bundleDir = Join-Path $root "resources\preview"
if (Test-Path $bundleDir) {
    # Copy the CONTENTS, not the directory itself: Copy-Item of a directory
    # into an existing "preview" folder nests it as preview\preview\... and
    # leaves the stale files in place (found deploying to Program Files).
    New-Item -ItemType Directory -Force -Path (Join-Path $dest "preview") | Out-Null
    Copy-Item (Join-Path $bundleDir "*") -Destination (Join-Path $dest "preview") -Recurse -Force
}

Write-Host "Installed: $dest\MarkdownNative.dll"
if (-not $KeepOld -and (Test-Path (Join-Path $dest "MarkdownNative.log"))) {
    Remove-Item (Join-Path $dest "MarkdownNative.log") -Force -ErrorAction SilentlyContinue
}
