#Requires -Version 5.1
<#
.SYNOPSIS
    Run an STM32 CMake (cube-cmake) build and colourise the console output.

.DESCRIPTION
    Wraps "cube-cmake --build --preset <Preset>" and prints every output line
    with an ANSI colour:
        * error lines     -> red
        * warning lines   -> yellow
        * everything else -> green
    Colour codes already emitted by the toolchain are stripped first, so the
    result is consistent. The exit code of the wrapped build is preserved, so
    VS Code reports the task as failed when the build fails.

    NOTE: this file is intentionally pure ASCII. PowerShell 5.1 reads .ps1
    files with the system ANSI code page unless they carry a UTF-8 BOM, so
    non-ASCII text here would be garbled.

.PARAMETER Preset
    CMake preset to build. Default: Debug.

.PARAMETER Command
    Build driver to invoke. Default: cube-cmake.

.PARAMETER CleanFirst
    Remove the build output before building (i.e. a full rebuild).

.PARAMETER ExtraArgs
    Extra arguments forwarded verbatim to the build driver.

.EXAMPLE
    .\tools\stm32-build.ps1 -Preset Debug

.EXAMPLE
    .\tools\stm32-build.ps1 -Preset Debug -CleanFirst
#>
[CmdletBinding()]
param(
    [string]   $Preset    = 'Debug',
    [string]   $Command   = 'cube-cmake',
    [string[]] $ExtraArgs = @(),
    [switch]   $CleanFirst
)

$ErrorActionPreference = 'Continue'

$esc    = [char]27
$red    = "$esc[31m"
$yellow = "$esc[33m"
$green  = "$esc[32m"
$cyan   = "$esc[36m"
$reset  = "$esc[0m"

$ansiPattern    = [regex]::Escape($esc) + '\[[0-9;]*[A-Za-z]'
$errorPattern   = '(?i)(^|[\s\[:>])(error|fatal error|undefined reference|multiple definition|CMake Error|FAILED:|ninja: build stopped|ld returned|cannot open|no such file)'
$warningPattern = '(?i)(^|[\s\[:>])warning'

$buildArgs = @('--build', '--preset', $Preset)
if ($CleanFirst) { $buildArgs += '--clean-first' }
if ($ExtraArgs.Count -gt 0) { $buildArgs += $ExtraArgs }

$errorCount   = 0
$warningCount = 0
$stopwatch    = [System.Diagnostics.Stopwatch]::StartNew()

Write-Host "$cyan>>> $Command $($buildArgs -join ' ')$reset"

& $Command @buildArgs 2>&1 | ForEach-Object {
    $line = if ($_ -is [System.Management.Automation.ErrorRecord]) { $_.ToString() } else { [string]$_ }
    $line = [regex]::Replace($line, $ansiPattern, '')
    $line = $line.TrimEnd("`r", "`n")

    if ([string]::IsNullOrWhiteSpace($line)) {
        Write-Host ''
    }
    elseif ($line -match $errorPattern) {
        $errorCount++
        Write-Host "$red$line$reset"
    }
    elseif ($line -match $warningPattern) {
        $warningCount++
        Write-Host "$yellow$line$reset"
    }
    else {
        Write-Host "$green$line$reset"
    }
}

if ($null -eq $LASTEXITCODE) { $exitCode = 0 } else { $exitCode = $LASTEXITCODE }
$stopwatch.Stop()

$status  = if ($exitCode -eq 0) { 'succeeded' } else { 'FAILED' }
$summary = 'Build {0} in {1:N1}s | {2} error line(s), {3} warning line(s)' -f `
    $status, $stopwatch.Elapsed.TotalSeconds, $errorCount, $warningCount

if ($exitCode -ne 0 -or $errorCount -gt 0) {
    Write-Host "$red$summary$reset"
    exit 1
}

if ($warningCount -gt 0) {
    Write-Host "$yellow$summary$reset"
}
else {
    Write-Host "$green$summary$reset"
}

exit 0
