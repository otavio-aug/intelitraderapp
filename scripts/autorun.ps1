param(
    [string]$BuildType = "Debug",
    [string]$AndroidAbi = "x86"
)

$ErrorActionPreference = "Stop"

function Stop-WithError {
    param([string]$Message)

    Write-Host ""
    Write-Host $Message -ForegroundColor Red
    exit 1
}

$projectDirectory = [System.IO.Path]::GetFullPath(
    (Join-Path $PSScriptRoot "..")
)

$gradleWrapper = Join-Path $projectDirectory "gradlew.bat"

$buildDirectory = Join-Path `
    $projectDirectory `
    "app\build\$BuildType\$AndroidAbi"

$remoteDirectory = "/data/local/tmp"

# Check whether Gradle Wrapper exists.
if (-not (Test-Path $gradleWrapper)) {
    Stop-WithError "Gradle Wrapper was not found: $gradleWrapper"
}

# Always run the native build before deploying.
$gradleTask = ":app:externalNativeBuild$BuildType"

Write-Host "Building the native executable..." -ForegroundColor Yellow
Write-Host "Gradle task: $gradleTask" -ForegroundColor DarkGray
Write-Host ""

Push-Location $projectDirectory

try {
    & $gradleWrapper $gradleTask

    if ($LASTEXITCODE -ne 0) {
        Stop-WithError "Native build failed with exit code $LASTEXITCODE."
    }
}
finally {
    Pop-Location
}

Write-Host ""
Write-Host "Native build completed successfully." -ForegroundColor Green
Write-Host ""

# Check whether ADB is available.
$adb = Get-Command adb -ErrorAction SilentlyContinue

if (-not $adb) {
    Stop-WithError "ADB was not found in PATH."
}

# Check whether the build directory exists.
if (-not (Test-Path $buildDirectory)) {
    Stop-WithError "Build directory was not found: $buildDirectory"
}

# Find the most recently modified extensionless file.
$executable = Get-ChildItem $buildDirectory -File |
    Where-Object {
        [string]::IsNullOrWhiteSpace($_.Extension)
    } |
    Sort-Object LastWriteTime -Descending |
    Select-Object -First 1

if (-not $executable) {
    Stop-WithError "No executable was found in: $buildDirectory"
}

$remoteExecutable = "$remoteDirectory/$($executable.Name)"

Write-Host "Build directory: $buildDirectory" -ForegroundColor DarkGray
Write-Host "Latest executable: $($executable.Name)" -ForegroundColor Cyan
Write-Host "Last modified: $($executable.LastWriteTime)" -ForegroundColor DarkGray
Write-Host ""

# Check whether the ADB server is listening on its default port.
$adbServer = Get-NetTCPConnection `
    -LocalPort 5037 `
    -State Listen `
    -ErrorAction SilentlyContinue

if (-not $adbServer) {
    $response = Read-Host "The ADB server is not running. Start it now? [Y/n]"

    if ([string]::IsNullOrWhiteSpace($response) -or $response -match "^[Yy]$") {
        Write-Host "Starting the ADB server..." -ForegroundColor Yellow

        & adb start-server

        if ($LASTEXITCODE -ne 0) {
            Stop-WithError "Failed to start the ADB server."
        }
    }
    else {
        Write-Host "Operation cancelled."
        exit 0
    }
}

# Find connected and authorized devices.
$devices = @(
    & adb devices |
        Select-String "^\S+\s+device$"
)

if ($devices.Count -eq 0) {
    Stop-WithError "No connected and authorized Android device was found."
}

if ($devices.Count -gt 1) {
    Stop-WithError "Multiple Android devices were found. Disconnect additional devices or specify a device serial."
}

# Restart adbd with root privileges.
Write-Host "Restarting ADB with root privileges..." -ForegroundColor Cyan
& adb root

if ($LASTEXITCODE -ne 0) {
    Stop-WithError "Failed to restart ADB with root privileges."
}

# adb root may temporarily disconnect the device.
& adb wait-for-device

if ($LASTEXITCODE -ne 0) {
    Stop-WithError "The Android device did not reconnect after adb root."
}

# Reverse the Redis port.
Write-Host "Reversing TCP port 6379..." -ForegroundColor Cyan
& adb reverse tcp:6379 tcp:6379

if ($LASTEXITCODE -ne 0) {
    Stop-WithError "Failed to reverse TCP port 6379."
}

# Push the executable.
Write-Host "Pushing $($executable.Name) to the device..." -ForegroundColor Cyan
& adb push $executable.FullName "$remoteDirectory/"

if ($LASTEXITCODE -ne 0) {
    Stop-WithError "Failed to push the executable to the device."
}

# Add execution permission.
Write-Host "Adding execution permission..." -ForegroundColor Cyan
& adb shell chmod +x $remoteExecutable

if ($LASTEXITCODE -ne 0) {
    Stop-WithError "Failed to add execution permission."
}

# Run the executable.
Write-Host "Running $($executable.Name)..." -ForegroundColor Green
Write-Host ""

& adb shell $remoteExecutable

if ($LASTEXITCODE -ne 0) {
    Stop-WithError "The executable exited with code $LASTEXITCODE."
}
