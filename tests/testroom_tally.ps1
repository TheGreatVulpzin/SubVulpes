# Sums the in-game test room results from the server logs.
# Each log line looks like: TESTROOM <number> <name> PASS|FAIL|SKIP code=<error>
# Usage: tests\testroom_tally.ps1 [-LogFolder <absolute path to a logs folder>]
# Without a folder it reads the logs folder of every test package in build\package.
param(
    [string]$LogFolder
)

$ErrorActionPreference = 'Stop'
if ($LogFolder) {
    $folders = @($LogFolder)
} else {
    $packages = Join-Path (Split-Path -Parent $PSScriptRoot) 'build\package'
    $folders = @(Get-ChildItem -LiteralPath $packages -Directory | ForEach-Object { Join-Path $_.FullName 'logs' })
}
$folders = @($folders | Where-Object { Test-Path -LiteralPath $_ })
if ($folders.Count -eq 0) { throw 'No log folder found.' }

$rows = @()
$logs = $folders | ForEach-Object { Get-ChildItem -LiteralPath $_ -Recurse -Filter server.log } | Sort-Object { $_.Directory.Name }
foreach ($log in $logs) {
    $stamp = $log.Directory.Name
    foreach ($line in (Select-String -Path $log.FullName -Pattern 'TESTROOM \d+ \S+ (PASS|FAIL|SKIP)')) {
        if ($line.Line -match 'TESTROOM (\d+) (\S+) (PASS|FAIL|SKIP)(?: code=(-?\d+))?') {
            $rows += [pscustomobject]@{ Stamp = $stamp; Number = [int]$Matches[1]; Name = $Matches[2]; Result = $Matches[3]; Code = $Matches[4] }
        }
    }
}
if ($rows.Count -eq 0) { Write-Output 'No test room results in these logs.'; return }

$stamps = @($rows.Stamp | Select-Object -Unique)
$newest = $stamps[-1]
$before = if ($stamps.Count -gt 1) { $stamps[-2] } else { $null }

Write-Output "Runs with results: $($stamps.Count). Newest run: $newest"
Write-Output 'Total results of all runs:'
$rows | Group-Object Result | ForEach-Object { Write-Output ("  {0}: {1}" -f $_.Name, $_.Count) }

# The last result of each case, over all runs.
$last = @{}
foreach ($r in $rows) { $last[$r.Name] = $r }
Write-Output ''
Write-Output 'Cases whose last result is not PASS:'
$last.Values | Where-Object { $_.Result -ne 'PASS' } | Sort-Object Number |
    ForEach-Object { Write-Output ("  {0,-20} {1} code={2} ({3})" -f $_.Name, $_.Result, $_.Code, $_.Stamp) }

# What changed between the two newest runs.
if ($before) {
    $a = @{}; $rows | Where-Object Stamp -eq $before | ForEach-Object { $a[$_.Name] = $_.Result }
    Write-Output ''
    Write-Output "Changed from run $before to run ${newest}:"
    $rows | Where-Object Stamp -eq $newest | ForEach-Object {
        $old = $a[$_.Name]
        if ($old -and $old -ne $_.Result) { Write-Output ("  {0,-20} {1} -> {2}" -f $_.Name, $old, $_.Result) }
    }
}

Write-Output ''
Write-Output "Cases with any result: $($last.Count)"
