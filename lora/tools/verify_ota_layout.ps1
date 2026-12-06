[CmdletBinding()]
param(
    [string]$PartitionFile = ''
)

$ErrorActionPreference = 'Stop'
$flashSizeBytes = 16MB

if ([string]::IsNullOrWhiteSpace($PartitionFile)) {
    $PartitionFile = Join-Path $PSScriptRoot '..\partitions_16mb.csv'
}

function Convert-PartitionNumber {
    param([Parameter(Mandatory = $true)][string]$Value)

    $trimmed = $Value.Trim()
    if ($trimmed.StartsWith('0x', [System.StringComparison]::OrdinalIgnoreCase)) {
        return [Convert]::ToUInt64($trimmed.Substring(2), 16)
    }

    return [Convert]::ToUInt64($trimmed, 10)
}

if (-not (Test-Path -LiteralPath $PartitionFile -PathType Leaf)) {
    throw "Partition file not found: $PartitionFile"
}

$entries = @()
foreach ($line in Get-Content -LiteralPath $PartitionFile) {
    $trimmed = $line.Trim()
    if (-not $trimmed -or $trimmed.StartsWith('#')) {
        continue
    }

    $columns = $trimmed.Split(',') | ForEach-Object { $_.Trim() }
    if ($columns.Count -lt 5) {
        throw "Invalid partition row: $line"
    }

    $entries += [PSCustomObject]@{
        Name = $columns[0]
        Type = $columns[1]
        SubType = $columns[2]
        Offset = Convert-PartitionNumber $columns[3]
        Size = Convert-PartitionNumber $columns[4]
    }
}

foreach ($required in 'otadata', 'ota_0', 'ota_1') {
    if (-not ($entries | Where-Object Name -eq $required)) {
        throw "Missing required OTA partition '$required'."
    }
}

$ota0 = $entries | Where-Object Name -eq 'ota_0' | Select-Object -First 1
$ota1 = $entries | Where-Object Name -eq 'ota_1' | Select-Object -First 1
if ($ota0.Type -ne 'app' -or $ota1.Type -ne 'app' -or $ota0.Size -ne $ota1.Size) {
    throw 'OTA slots must both be app partitions with equal size.'
}

$ordered = $entries | Sort-Object Offset
for ($i = 0; $i -lt ($ordered.Count - 1); $i++) {
    $currentEnd = $ordered[$i].Offset + $ordered[$i].Size
    if ($currentEnd -gt $ordered[$i + 1].Offset) {
        throw "Partitions '$($ordered[$i].Name)' and '$($ordered[$i + 1].Name)' overlap."
    }
}

$last = $ordered | Select-Object -Last 1
if (($last.Offset + $last.Size) -gt $flashSizeBytes) {
    throw "Partition layout exceeds 16 MiB flash."
}

Write-Output ("OTA partition layout valid: two {0:N0}-byte slots, ending at 0x{1:X}." -f $ota0.Size, ($last.Offset + $last.Size))
