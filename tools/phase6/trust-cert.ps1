# Installs the FreeFlow Launchpad signing certificate on an Xbox in Developer Mode.
#
# The Xbox Device Portal web UI has no certificate picker: its Apps page takes the app package and
# optional dependency packages only. Certificates go in through the package-manager REST endpoint
# below, which is the same one Microsoft's deployment tools use. Nothing is installed here except
# this one public certificate, and it can be repeated safely.
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File tools\phase6\trust-cert.ps1 -ConsoleIp 10.0.0.212
#   ... -User uXbox -Password secret      (omit either and you are prompted)
param(
    [Parameter(Mandatory = $true)][string]$ConsoleIp,
    [string]$User,
    [string]$Password,
    [string]$Cer = ""
)

$ErrorActionPreference = "Stop"

if (-not $Cer) {
    $Cer = Join-Path $PSScriptRoot "..\certs\FreeFlowLaunchpad.cer"
}
$Cer = (Resolve-Path $Cer).Path
$name = [IO.Path]::GetFileName($Cer)

if (-not $User) { $User = Read-Host "Device Portal username" }
if (-not $Password) {
    $secure = Read-Host "Device Portal password" -AsSecureString
    $Password = [Runtime.InteropServices.Marshal]::PtrToStringAuto(
        [Runtime.InteropServices.Marshal]::SecureStringToBSTR($secure))
}

# The portal serves a self-signed TLS certificate, so validation is bypassed for this one call.
$handler = New-Object System.Net.Http.HttpClientHandler
$handler.ServerCertificateCustomValidationCallback = { param($a, $b, $c, $d) $true }
$client = New-Object System.Net.Http.HttpClient($handler)
$client.Timeout = [TimeSpan]::FromSeconds(30)
$client.DefaultRequestHeaders.Authorization = New-Object System.Net.Http.Headers.AuthenticationHeaderValue(
    "Basic", [Convert]::ToBase64String([Text.Encoding]::ASCII.GetBytes("${User}:${Password}")))

$bytes = [IO.File]::ReadAllBytes($Cer)
$form = New-Object System.Net.Http.MultipartFormDataContent
$file = New-Object System.Net.Http.ByteArrayContent(, $bytes)
$file.Headers.ContentType = [System.Net.Http.Headers.MediaTypeHeaderValue]::Parse("application/octet-stream")
$form.Add($file, "file", $name)

$uri = "https://${ConsoleIp}:11443/api/app/packagemanager/certificate?package=$name"
Write-Output "POST $uri"

try {
    $response = $client.PostAsync($uri, $form).Result
    $body = $response.Content.ReadAsStringAsync().Result
    Write-Output ("HTTP {0} {1}" -f [int]$response.StatusCode, $response.ReasonPhrase)
    if ($body) { Write-Output $body }
    if (-not $response.IsSuccessStatusCode) { exit 1 }
    Write-Output "Certificate sent. Retry the app install now."
}
catch {
    Write-Output ("Failed: " + $_.Exception.Message)
    Write-Output "Check the console IP, that Device Portal is enabled, and the username/password"
    Write-Output "set under Dev Home -> Remote Access Settings."
    exit 1
}
