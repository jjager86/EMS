# Fetch authenticated device diagnostics (GET /api/debug).
# Usage:
#   $env:OTA_PASSWORD = '...'   # same as config-secrets.h; never commit
#   .\tools\fetch-diag.ps1 [-Ip 172.16.254.30]
param(
    [string]$Ip = "172.16.254.30",
    [string]$User = "admin"
)
if (-not $env:OTA_PASSWORD) {
    Write-Error "Set env OTA_PASSWORD (device OTA/web password) before running."
    exit 1
}
$pair = "${User}:$($env:OTA_PASSWORD)"
$b64 = [Convert]::ToBase64String([Text.Encoding]::ASCII.GetBytes($pair))
Invoke-RestMethod -Uri "http://${Ip}/api/debug" -Headers @{ Authorization = "Basic $b64" }
Write-Host "`nTelnet live logs: telnet $Ip 23  (same password at prompt)"