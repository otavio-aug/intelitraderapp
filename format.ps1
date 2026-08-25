$ErrorActionPreference = "Stop"

$sourceDirectory = Join-Path $PSScriptRoot "app\src\main\cpp"

if (-not (Test-Path $sourceDirectory)) {
    Write-Error "Not found: $sourceDirectory"
    exit 1
}

$clangFormat = Get-Command clang-format -ErrorAction SilentlyContinue

if (-not $clangFormat) {
    Write-Error @"
clang-format not found.

Run:
winget install LLVM.LLVM

Then reboot terminal.
"@
    exit 1
}

$extensions = @(
    "*.c",
    "*.cc",
    "*.cpp",
    "*.cxx",
    "*.h",
    "*.hh",
    "*.hpp"
)

$files = Get-ChildItem $sourceDirectory `
    -Recurse `
    -File `
    -Include $extensions

if ($files.Count -eq 0) {
    Write-Host "No C/C++ files found."
    exit 0
}

Write-Host "Formatting $($files.Count) files..."

foreach ($file in $files) {
    Write-Host "  $($file.FullName)"
    & $clangFormat.Source -i -style=file $file.FullName

    if ($LASTEXITCODE -ne 0) {
        Write-Error "Error formatting: $($file.FullName)"
        exit $LASTEXITCODE
    }
}

Write-Host ""
Write-Host "Formatting completed successfully."
