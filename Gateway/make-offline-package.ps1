# Builds a folder to carry the gateway into a closed network (USB / approved media):
#   powershell -ExecutionPolicy Bypass -File make-offline-package.ps1 [-NodeInstaller C:\path\node-v22.x.x-x64.msi]
# Result: ..\SimSpark-Gateway-offline\ with the gateway (without local users, certificates or logs),
# the Node.js installer if given, and the closed-network instructions.
param([string]$NodeInstaller = "")
$ErrorActionPreference = "Stop"
$src = $PSScriptRoot
$out = Join-Path (Split-Path $src -Parent) "SimSpark-Gateway-offline"
if (Test-Path $out) { Remove-Item $out -Recurse -Force }
New-Item -ItemType Directory $out | Out-Null
$gw = Join-Path $out "Gateway"
robocopy $src $gw /E /XD data certs node_modules /XF config.json *.log | Out-Null
Copy-Item (Join-Path (Split-Path $src -Parent) "Docs\ClosedNetwork.md") $out
if ($NodeInstaller) { Copy-Item $NodeInstaller $out }
Write-Host "Offline package: $out"
if (-not $NodeInstaller) { Write-Warning "No Node.js installer added - download node-v22 LTS x64 .msi from nodejs.org and pass -NodeInstaller" }
