# Compatibility entry point. The filename never selects a physical port.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Instance,
    [Parameter(Mandatory)][string]$ExpectedMac,
    [Parameter(Mandatory)][string]$Backup,
    [switch]$InitializeBlank
)
& "$PSScriptRoot/flash-monitor.ps1" @PSBoundParameters -Build "$PSScriptRoot/build-c6"
exit $LASTEXITCODE
