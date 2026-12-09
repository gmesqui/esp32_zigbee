[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Instance,
    [Parameter(Mandatory)][string]$ExpectedMac,
    [Parameter(Mandatory)][string]$Backup,
    [Parameter(Mandatory)][string]$Build,
    [switch]$InitializeBlank
)
$ErrorActionPreference = 'Stop'
$tool = Join-Path $PSScriptRoot 'tools/serial_install.py'
$arguments = @($tool, '--instance', $Instance, '--expected-mac', $ExpectedMac,
               '--backup', $Backup, '--build', $Build)
if ($InitializeBlank) { $arguments += '--initialize-blank' }
& python @arguments
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $env:LOCALAPPDATA 'ESPSerieWin/ESP-Serie.cmd') console $Instance
exit $LASTEXITCODE
