#!/usr/bin/env pwsh
# Take out of the Windows package what the app never loads.
param(
    [Parameter(Mandatory = $true)]
    [string]$Dir
)

$ErrorActionPreference = "Stop"
$freed = 0
foreach ($rel in & "$PSScriptRoot\unused-windows-files.ps1") {
    $p = Join-Path $Dir $rel
    if (!(Test-Path $p)) { continue }   # another Qt may not bring it
    $freed += (Get-ChildItem $p -Recurse -File | Measure-Object Length -Sum).Sum
    Remove-Item $p -Recurse -Force
}
Write-Host ("Trimmed {0:N1} MB the app never loads" -f ($freed / 1MB))
