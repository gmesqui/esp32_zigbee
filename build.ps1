[CmdletBinding()]
param([string]$IdfProfile = $env:ESP_IDF_POWERSHELL_PROFILE)

$ErrorActionPreference = 'Stop'
if ($IdfProfile) {
    $profilePath = (Resolve-Path -LiteralPath $IdfProfile).Path
    . $profilePath
}
if (-not (Get-Command idf.py -ErrorAction SilentlyContinue)) {
    throw 'Activa ESP-IDF o indica su perfil de PowerShell con -IdfProfile o ESP_IDF_POWERSHELL_PROFILE.'
}
Push-Location $PSScriptRoot
try {
    & idf.py build
    exit $LASTEXITCODE
} finally {
    Pop-Location
}
