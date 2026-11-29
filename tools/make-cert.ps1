# Creates the self-signed certificate that signs the FreeFlow Launchpad package.
# The subject must match Identity/@Publisher in Package.appxmanifest, and the certificate must be
# trusted on the Xbox before Device Portal will install the .msix.
param(
    [string]$Subject = "CN=FreeFlow",
    [string]$OutDir = "$PSScriptRoot\certs",
    [string]$Password = "freeflow"
)

$ErrorActionPreference = "Stop"
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$cert = Get-ChildItem Cert:\CurrentUser\My | Where-Object { $_.Subject -eq $Subject } |
    Sort-Object NotAfter -Descending | Select-Object -First 1
if (-not $cert) {
    $cert = New-SelfSignedCertificate `
        -Type Custom `
        -Subject $Subject `
        -KeyUsage DigitalSignature `
        -FriendlyName "FreeFlow Launchpad package signing" `
        -CertStoreLocation "Cert:\CurrentUser\My" `
        -TextExtension @("2.5.29.37={text}1.3.6.1.5.5.7.3.3", "2.5.29.19={text}")
}

$pfx = Join-Path $OutDir "FreeFlowLaunchpad.pfx"
$cer = Join-Path $OutDir "FreeFlowLaunchpad.cer"
$secure = ConvertTo-SecureString -String $Password -Force -AsPlainText
Export-PfxCertificate -Cert $cert -FilePath $pfx -Password $secure | Out-Null
Export-Certificate -Cert $cert -FilePath $cer | Out-Null

Write-Output "THUMBPRINT=$($cert.Thumbprint)"
Write-Output "PFX=$pfx"
Write-Output "CER=$cer"
