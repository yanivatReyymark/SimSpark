# Trust the gateway's certificate on this PC, so the browser stops showing "Not secure".
# Run once on every PC that opens the web page (no Administrator needed: current user only).
# Chrome and Edge use the Windows store; Firefox needs security.enterprise_roots.enabled = true.
#   powershell -ExecutionPolicy Bypass -File trust-cert.ps1 [-CertFile <path to server.cer>]
param([string]$CertFile = (Join-Path $PSScriptRoot "certs\server.cer"))

if (-not (Test-Path $CertFile)) {
  Write-Host "Certificate not found: $CertFile" -ForegroundColor Red
  Write-Host "Copy server.cer from the gateway's certs folder and pass it with -CertFile."
  exit 1
}
$cert = New-Object System.Security.Cryptography.X509Certificates.X509Certificate2 $CertFile
Write-Host "Certificate: $($cert.Subject)  valid until $($cert.NotAfter.ToString('yyyy-MM-dd'))"
Write-Host "Windows will ask you to confirm - answer Yes."
Import-Certificate -FilePath $CertFile -CertStoreLocation Cert:\CurrentUser\Root | Out-Null
if ($?) { Write-Host "Trusted. Close all browser windows and open the page again." -ForegroundColor Green }
