# Fetches the miniz 3.0.2 source for the log rotation of the server. The source goes to third_party/miniz, which git ignores.
# Without it the server still builds, and an old log is renamed but not compressed.
# miniz is free software (MIT license, RAD Game Tools and Valve Software). The license text goes with the source (third_party/miniz/LICENSE).
# Usage: tools\log\fetch_miniz.ps1
[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$target = Join-Path $repo 'third_party\miniz'
$url = 'https://github.com/richgel999/miniz/releases/download/3.0.2/miniz-3.0.2.zip'
$sha256 = 'ada38db0b703a56d3dd6d57bf84a9c5d664921d870d8fea4db153979fb5332c5'

if (Test-Path -LiteralPath (Join-Path $target 'miniz.c')) {
    Write-Output "miniz is already in $target."
    return
}
$work = Join-Path ([IO.Path]::GetTempPath()) ('miniz-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work | Out-Null
try {
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    $archive = Join-Path $work 'miniz.zip'
    Invoke-WebRequest -Uri $url -OutFile $archive -UseBasicParsing
    $hash = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($hash -ne $sha256) { throw "The SHA-256 of the download is $hash. It must be $sha256." }
    $source = Join-Path $work 'source'
    Expand-Archive -LiteralPath $archive -DestinationPath $source
    New-Item -ItemType Directory -Path $target -Force | Out-Null
    foreach ($name in 'miniz.c', 'miniz.h', 'LICENSE') {
        Copy-Item -LiteralPath (Join-Path $source $name) -Destination $target -Force
    }
    Write-Output "miniz 3.0.2 is in $target."
} finally {
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}
