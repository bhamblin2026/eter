[CmdletBinding()]
param(
    [string]$MsysRoot = $(if ($env:MSYS2_ROOT) { $env:MSYS2_ROOT } else { 'C:\msys64' })
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$bash = Join-Path $MsysRoot 'usr\bin\bash.exe'
if (-not (Test-Path -LiteralPath $bash -PathType Leaf)) {
    throw "MSYS2 bash was not found at $bash. Pass -MsysRoot for an existing isolated installation."
}
$compiler = Join-Path $MsysRoot 'ucrt64\bin\g++.exe'
if (-not (Test-Path -LiteralPath $compiler -PathType Leaf)) {
    throw 'The UCRT64 compiler is missing. Approve and install the prerequisites listed in scripts/build_windows.sh before retrying.'
}

$logDir = Join-Path $root 'build\verification'
New-Item -ItemType Directory -Force -Path $logDir | Out-Null
$log = Join-Path $logDir ('windows-{0}.log' -f (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
$oldSystem, $oldHere, $oldRoot = $env:MSYSTEM, $env:CHERE_INVOKING, $env:ETER_VERIFY_ROOT
try {
    $env:MSYSTEM = 'UCRT64'
    $env:CHERE_INVOKING = '1'
    $env:ETER_VERIFY_ROOT = $root
    Write-Host "Building and verifying in $root\build. Log: $log"
    # Redirect in the shell so native stderr stays in the same ordered log.
    & $bash --login -c 'cd "$(cygpath -u "$ETER_VERIFY_ROOT")" && sh scripts/verify_windows_scheduling.sh >"$1" 2>&1' verify $log.Replace('\', '/')
    $result = $LASTEXITCODE
    Get-Content -LiteralPath $log -Tail 40
    if ($result -ne 0) { throw "Éter verification failed (exit $result). See $log for prerequisites, build or test diagnostics." }
    $versionLine = Select-String -LiteralPath (Join-Path $root 'CMakeLists.txt') -Pattern '^project\(eter VERSION ([0-9.]+)' | Select-Object -First 1
    if (-not $versionLine) { throw 'Could not determine the compiled package name.' }
    $version = $versionLine.Matches[0].Groups[1].Value
    $exe = Join-Path $root 'build\win\eter.exe'
    $zip = Join-Path $root "build\Eter-$version-win64.zip"
    if (-not (Test-Path -LiteralPath $exe -PathType Leaf) -or -not (Test-Path -LiteralPath $zip -PathType Leaf)) {
        throw "Verification returned success but an expected development artifact is missing. See $log."
    }
    Write-Host "Verified development executable: $exe"
    Write-Host "Verified development package: $zip"
} finally {
    $env:MSYSTEM, $env:CHERE_INVOKING, $env:ETER_VERIFY_ROOT = $oldSystem, $oldHere, $oldRoot
}
