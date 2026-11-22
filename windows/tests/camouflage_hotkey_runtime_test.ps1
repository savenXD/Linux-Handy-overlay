# Run explicitly on an interactive desktop with Cronq already running.
param([string]$BinDir = (Join-Path $PSScriptRoot '../build/Release'))
$ErrorActionPreference='Stop'
$cli=Join-Path $BinDir 'cronq.exe'
$keys=Join-Path $BinDir 'sendkeys.exe'
function Mode {
    $status=& $cli status
    if ($status -notmatch 'APPEARANCE=(\d)') { throw "Missing appearance status: $status" }
    return [int]$Matches[1]
}
& $keys shift+k+x
$initial=Mode
try {
    if ($initial -ge 2) { & $keys shift+c }
    $normal=Mode
    & $keys shift+c
    $camouflage=if($normal -eq 0){3}else{2}
    if ((Mode) -ne $camouflage) { throw 'Shift+C did not enable camouflage' }
    & $keys shift+t
    if ((Mode) -ne (5-$camouflage)) { throw 'Shift+T did not invert transparent text color' }
    & $keys shift+t
    if ((Mode) -ne $camouflage) { throw 'Shift+T did not restore transparent text color' }
    & $keys shift+c
    if ((Mode) -ne $normal) { throw 'Shift+C did not restore previous appearance' }
    & $keys shift+k shift+c shift+t
    if ((Mode) -ne $normal) { throw 'Shift+C bypassed the temporary lock' }
    & $keys shift+k+x
    & $keys shift+c
    if ((Mode) -ne $camouflage) { throw 'Shift+C did not work after unlock' }
    & $keys shift+c
    Write-Output 'camouflage_hotkey_runtime_test: all checks passed'
} finally {
    & $keys shift+k+x
    if ((Mode) -ne $initial) { & $keys shift+c }
    & $cli show
}
