# Copy the OverRosa host module into src/overrosa/ and write the pin.
#
# The vendored files are the host module and the shared rule files that the host
# needs. The list is the include closure of the host, kept as a fixed list so a
# hand edit or a missing file fails the CI check. The copy is byte for byte from
# one commit of the OverRosa checkout.
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File tools/overrosa/update.ps1 -From <overrosa checkout> -Commit <sha>
param(
    [Parameter(Mandatory = $true)][string]$From,
    [Parameter(Mandatory = $true)][string]$Commit
)

$ErrorActionPreference = 'Stop'

# The files of the host module, relative to src/ in the OverRosa checkout.
$Files = @(
    'host/host.c', 'host/host_head.c', 'host/host_request.c', 'host/host_catalog.c',
    'host/host_offer.c', 'host/host_net.c',
    'host/host.h', 'host/host_catalog.h', 'host/host_offer.h', 'host/host_request.h',
    'host/host_head.h', 'host/host_net.h',
    'common/wire.c', 'common/offer.c', 'common/json_read.c', 'common/sha256.c',
    'common/asset_registry.c', 'common/asset_slots.c', 'common/name_rules.c',
    'common/mod_manifest.c', 'common/media_check.c', 'common/map_check.c',
    'common/asset_core.c', 'common/assets.h',
    'common/wire.h', 'common/offer.h', 'common/json_read.h', 'common/sha256.h',
    'common/asset_registry.h', 'common/asset_slots.h', 'common/asset_core.h',
    'common/mod_manifest.h', 'common/media_check.h', 'common/map_check.h', 'common/files.h',
    'common/content_limits.h', 'common/chunk_file.c', 'common/chunk_file.h', 'common/block_chunks.c',
    'common/block_chunks.h', 'common/building_chunks.c', 'common/building_chunks.h',
    'common/city_chunks.c', 'common/city_chunks.h', 'common/content_file.c', 'common/content_file.h',
    'common/item_records.c', 'common/item_records.h', 'common/vehicle_records.c', 'common/vehicle_records.h'
)

$Root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$Target = Join-Path $Root 'src/overrosa'

if (-not (Test-Path (Join-Path $From '.git'))) {
    throw "The folder $From is not a git checkout."
}
$Head = (& git -C $From rev-parse HEAD).Trim()
$Full = (& git -C $From rev-parse "$Commit^{commit}").Trim()
if ($Head -ne $Full) {
    throw "The checkout HEAD is $Head, not $Commit ($Full)."
}
if (& git -C $From status --porcelain) {
    throw "The checkout $From is dirty. Commit or clean it first."
}
foreach ($f in $Files) {
    if (-not (Test-Path (Join-Path $From (Join-Path 'src' $f)))) {
        throw "The checkout is missing src/$f."
    }
}

# Clear the old vendored copy so a file that left the list does not stay behind.
if (Test-Path $Target) {
    Remove-Item -Recurse -Force $Target
}

$lines = @("commit $Commit")
foreach ($f in $Files) {
    $dest = Join-Path $Target $f
    New-Item -ItemType Directory -Force (Split-Path -Parent $dest) | Out-Null
    Copy-Item (Join-Path $From (Join-Path 'src' $f)) $dest
    $hash = (Get-FileHash -Algorithm SHA256 $dest).Hash.ToLowerInvariant()
    $lines += "$hash  $f"
}
Set-Content -Path (Join-Path $Target 'PIN.txt') -Value $lines -Encoding ASCII

Write-Output "Vendored $($Files.Count) files from $From at $Commit into src/overrosa/."
