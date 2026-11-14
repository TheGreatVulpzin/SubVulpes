# Builds a probe plugin (a C file in tests/) and runs the real server with it in a temporary folder. It prints the lines of the server log
# that start with PROBE. The server needs the game data, so this tool is not part of ctest. It uses port 27998.
# Usage: tests\probe_run.ps1 -Source tests\duel_probe.c -DataFolder DIR [-Capabilities read,write,ai,props,server_control] [-Mode 0] [-Seconds 120]
#   DIR is a server folder that holds data\ (for example the folder of a server package).
[CmdletBinding()]
param([Parameter(Mandatory = $true)][string]$Source,
      [Parameter(Mandatory = $true)][string]$DataFolder,
      [string]$Capabilities = 'read,write,ai,props,server_control',
      [string]$Mode = '0',
      [int]$Seconds = 120,
      [string]$ServerExe = 'build\server\subvulpes_server.exe',
      [int]$Port = 27998)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$exe = [IO.Path]::GetFullPath((Join-Path $repo $ServerExe))
$source = [IO.Path]::GetFullPath((Join-Path $repo $Source))
$data = [IO.Path]::GetFullPath($DataFolder)
if (-not (Test-Path -LiteralPath $exe)) { throw "No server at $exe." }
if (-not (Test-Path -LiteralPath (Join-Path $data 'data'))) { throw "No data folder in $data." }

$work = Join-Path $repo ('build\probe-' + [Guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Path $work | Out-Null
try {
    $bat = 'C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars32.bat'
    $plugin = Join-Path $work 'plugins\test.probe'
    New-Item -ItemType Directory -Path $plugin -Force | Out-Null
    $build = "`"$bat`" >nul 2>nul && cl /nologo /LD /W3 /I `"$repo\src\plugins`" `"$source`" /Fe:`"$plugin\probe.dll`" /Fo:`"$work\\`" >nul"
    cmd /c $build
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path (Join-Path $plugin 'probe.dll'))) { throw 'The probe plugin did not build.' }
    [IO.File]::WriteAllText((Join-Path $plugin 'plugin.ini'),
        "[plugin]`nid=test.probe`nversion=0.1.0`nlibrary=probe.dll`napi=1`ncapabilities=$Capabilities`nlive=1`n")
    $hash = (Get-FileHash -LiteralPath (Join-Path $plugin 'probe.dll') -Algorithm SHA256).Hash.ToLowerInvariant()
    [IO.File]::WriteAllText((Join-Path $work 'plugins\plugins.ini'), "[plugins]`ntest.probe=enabled`n")
    [IO.File]::WriteAllText((Join-Path $work 'plugins\native-approvals.ini'), "[native]`ntest.probe=$hash`n")
    & robocopy (Join-Path $data 'data') (Join-Path $work 'data') /E /NFL /NDL /NJH /NJS /NP | Out-Null
    # World mode (gametype 4), like the test server.
    [IO.File]::WriteAllText((Join-Path $work 'config.txt'), "servername=probe`nport=$Port`ngametype=4`nmaxnumofplayers=8`nroundtime=7`nsetcpuaffinity=0`nvoicechat=1`n")
    Copy-Item -LiteralPath $exe -Destination (Join-Path $work 'subvulpes_server.exe')
    $env:SV_PROBE_MODE = $Mode
    $env:SV_LOG = Join-Path $work 'server.log'
    $process = Start-Process -FilePath (Join-Path $work 'subvulpes_server.exe') -WorkingDirectory $work -PassThru -WindowStyle Hidden
    if (-not $process.WaitForExit($Seconds * 1000)) { $process.Kill(); Write-Output "The server did not end in $Seconds seconds." }
    else { Write-Output "The server ended with exit code $($process.ExitCode)." }
    $log = Join-Path $work 'server.log'
    if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log | Where-Object { $_ -match 'PROBE|WARNING|skips|failed|refused' } | ForEach-Object { Write-Output $_ } }
    else { Write-Output 'No server log.' }
} finally {
    Remove-Item Env:SV_PROBE_MODE -ErrorAction SilentlyContinue
    Remove-Item Env:SV_LOG -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}
