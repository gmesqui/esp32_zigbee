$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$instance = 'c' * 24
$mac = '12:34:56:78:9A:BC'
$backup = 'C:\simulated backups\copia Ramón & Ana.bin'
$received = [Collections.Generic.List[string]]::new()
# Stop before starting a console. All scripts must delegate to the guarded installer.
function python {
    foreach ($part in $args) { $received.Add([string]$part) }
    $global:LASTEXITCODE = 19
}
$paths = @((Join-Path $root 'flash-monitor.ps1'))
$paths += @(Get-ChildItem -LiteralPath $root -Filter 'flash-c6-com*.ps1' | ForEach-Object FullName)
foreach ($path in $paths) {
    $params = @{Instance=$instance; ExpectedMac=$mac; Backup=$backup}
    if ((Split-Path -Leaf $path) -eq 'flash-monitor.ps1') { $params.Build = 'test-build' }
    $received.Clear()
    & $path @params
    if ($LASTEXITCODE -ne 19 -or $received[0] -notlike '*serial_install.py' -or
        ($received -join ' ') -match '\bCOM[0-9]+\b') { throw "Delegación incorrecta en $path" }
    foreach ($pair in @{ '--instance'=$instance; '--expected-mac'=$mac; '--backup'=$backup }.GetEnumerator()) {
        $i = $received.IndexOf($pair.Key)
        if ($i -lt 0 -or $received[$i+1] -ne $pair.Value) { throw "Argumento perdido en $path" }
    }
}
foreach ($old in (Get-ChildItem -LiteralPath $root -Filter 'idf-with-com*.ps1')) {
    $rejected = $false
    try { & $old.FullName flash monitor } catch { $rejected = $_.Exception.Message -like '*ExpectedMac*' }
    if (-not $rejected) { throw "El acceso antiguo permitió grabar: $old" }
}
Write-Output 'Los cinco lanzadores delegan con identidad y los dos accesos históricos rechazan flash.'
