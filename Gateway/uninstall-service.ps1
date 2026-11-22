# Stops and removes the SimSpark gateway background task and its firewall rule.
#   powershell -ExecutionPolicy Bypass -File uninstall-service.ps1     (as Administrator)
#Requires -RunAsAdministrator
param([string]$TaskName = "SimSpark Gateway")
if (Get-ScheduledTask -TaskName $TaskName -ErrorAction SilentlyContinue) {
  Stop-ScheduledTask -TaskName $TaskName -ErrorAction SilentlyContinue
  Unregister-ScheduledTask -TaskName $TaskName -Confirm:$false
  Write-Host "Removed task '$TaskName'"
}
Get-NetFirewallRule -DisplayName "SimSpark Gateway (TCP *" -ErrorAction SilentlyContinue | Remove-NetFirewallRule

# stop the restart loop first, then the gateway itself (node.exe running server.js)
Get-CimInstance Win32_Process -Filter "Name='cmd.exe'" | Where-Object { $_.CommandLine -like "*run-gateway.cmd*" } |
  ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
Get-CimInstance Win32_Process -Filter "Name='node.exe'" | Where-Object { $_.CommandLine -like "*server.js*" } |
  ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue; Write-Host "Stopped node (pid $($_.ProcessId))" }
