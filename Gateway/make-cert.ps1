# Self-signed HTTPS certificate for the SimSpark gateway (Windows 10 / Server 2019 or later).
#   powershell -ExecutionPolicy Bypass -File make-cert.ps1 [-HostName srv01] [-IpAddress 10.0.0.5] [-Password simspark]
# Writes certs\server.pfx (used by the gateway) and certs\server.cer (install it on client PCs under
# "Trusted Root Certification Authorities" to remove the browser warning).
param(
  [string]$HostName = $env:COMPUTERNAME,
  [string]$IpAddress = "",
  [string]$Password = "simspark"
)
$ErrorActionPreference = "Stop"
$dir = Join-Path $PSScriptRoot "certs"
New-Item -ItemType Directory -Force $dir | Out-Null

$san = "DNS=$HostName&DNS=localhost&IPAddress=127.0.0.1"
if ($IpAddress) { $san += "&IPAddress=$IpAddress" }

$cert = New-SelfSignedCertificate -Subject "CN=$HostName" -FriendlyName "SimSpark gateway" `
  -TextExtension @("2.5.29.17={text}$san") -CertStoreLocation "Cert:\CurrentUser\My" `
  -KeyExportPolicy Exportable -KeyAlgorithm RSA -KeyLength 2048 -NotAfter (Get-Date).AddYears(3)

$secure = ConvertTo-SecureString -String $Password -Force -AsPlainText
Export-PfxCertificate -Cert $cert -FilePath (Join-Path $dir "server.pfx") -Password $secure -CryptoAlgorithmOption AES256_SHA256 | Out-Null
Export-Certificate -Cert $cert -FilePath (Join-Path $dir "server.cer") | Out-Null
Remove-Item -Path ("Cert:\CurrentUser\My\" + $cert.Thumbprint)

Write-Host "Created certs\server.pfx and certs\server.cer for $san"
Write-Host "Set tls.passphrase in config.json if you changed the password."
