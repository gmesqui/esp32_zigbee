# Legacy build-only entry point.
if ($args.Count -eq 1 -and $args[0] -eq 'build') {
    & "$PSScriptRoot/build.ps1"
    exit $LASTEXITCODE
}
throw 'Para cargar usa flash-monitor.ps1 con Instance, ExpectedMac, Backup y Build. Para consola usa monitor.ps1 -Instance ID.'
