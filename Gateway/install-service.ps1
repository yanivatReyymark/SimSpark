# Runs the SimSpark gateway in the background on this PC: starts at boot (no login needed),
# restarts if it stops, and opens its port in Windows Firewall (Domain / Private networks).
# Run once, as Administrator:
#   powershell -ExecutionPolicy Bypass -File install-service.ps1
# Remove with uninstall-service.ps1. Output goes to data\gateway.log.
#Requires -RunAsAdministrator
param([string]$TaskName = "SimSpark Gateway")
$ErrorActionPreference = "Stop"
$dir = $PSScriptRoot

$node = (Get-Command node -ErrorAction SilentlyContinue).Source
if (-not $node) { throw "Node.js not found. Install Node.js 22 LTS first (see Docs\ClosedNetwork.md)." }
$version = (& $node --version).TrimStart("v").Split(".")[0]
if ([int]$version -lt 22) { throw "Node.js $(& $node --version) is too old - 22 or later is needed." }

$configFile = Join-Path $dir "config.json"
if (-not (Test-Path $configFile)) { $configFile = Join-Path $dir "config.example.json" }
$config = Get-Content $configFile -Raw | ConvertFrom-Json
$port = if ($config.listen.port) { [int]$config.listen.port } else { 8443 }

if (-not (Test-Path (Join-Path $dir "data\users.json"))) {
  Write-Warning "No users yet. Create one first:  node server.js adduser <name> admin"
}

# cmd.exe runs run-gateway.cmd, which restarts node whenever it exits
$action = New-ScheduledTaskAction -Execute "cmd.exe" -Argument "/c set SIMSPARK_NODE=$node&& `"$dir\run-gateway.cmd`"" -WorkingDirectory $dir
$trigger = New-ScheduledTaskTrigger -AtStartup
$settings = New-ScheduledTaskSettingsSet -RestartCount 999 -RestartInterval (New-TimeSpan -Minutes 1) `
  -ExecutionTimeLimit ([TimeSpan]::Zero) -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -StartWhenAvailable `
  -MultipleInstances IgnoreNew
$principal = New-ScheduledTaskPrincipal -UserId "SYSTEM" -LogonType ServiceAccount -RunLevel Highest
Register-ScheduledTask -TaskName $TaskName -Action $action -Trigger $trigger -Settings $settings -Principal $principal `
  -Description "SimSpark Web gateway ($dir)" -Force | Out-Null

$rule = "SimSpark Gateway (TCP $port)"
if (-not (Get-NetFirewallRule -DisplayName $rule -ErrorAction SilentlyContinue)) {
  New-NetFirewallRule -DisplayName $rule -Direction Inbound -Protocol TCP -LocalPort $port -Action Allow -Profile Domain, Private | Out-Null
}

Start-ScheduledTask -TaskName $TaskName
Start-Sleep -Seconds 3
$scheme = if (Test-Path (Join-Path $dir "certs\server.pfx")) { "https" } else { "http" }
try {
  $health = Invoke-RestMethod -Uri "${scheme}://localhost:$port/api/health" -SkipCertificateCheck -TimeoutSec 5
  Write-Host "Gateway running: ${scheme}://$($env:COMPUTERNAME):$port  (generator connected: $($health.generator))"
} catch {
  # Windows PowerShell 5 has no -SkipCertificateCheck; the task log tells the rest
  Write-Host "Task '$TaskName' installed and started. Check data\gateway.log, then open ${scheme}://$($env:COMPUTERNAME):$port"
}
