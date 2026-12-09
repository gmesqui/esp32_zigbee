param([Parameter(Mandatory)][string]$Instance)
& (Join-Path $env:LOCALAPPDATA 'ESPSerieWin/ESP-Serie.cmd') console $Instance
exit $LASTEXITCODE
