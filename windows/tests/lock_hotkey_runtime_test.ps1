# Run explicitly against a running Cronq on an interactive Windows desktop.
# Exercises only the temporary lock; never sends the destructive kill chord.
param([string]$BinDir = (Join-Path $PSScriptRoot '../build/Release'))
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$cli = Join-Path $BinDir 'cronq.exe'
$keys = Join-Path $BinDir 'sendkeys.exe'
function Assert-Status([string]$Expected) {
    $status = & $cli status
    if ($status -notmatch $Expected) { throw "Expected $Expected, got $status" }
}
try {
    & $keys shift+k+x # Start unlocked, regardless of initial lock state.
    & $cli show
    & $keys shift+k
    Assert-Status 'VISIBLE=FALSE'
    Assert-Status 'LOCKED=TRUE'
    $lockedStatus = & $cli status
    & $keys shift+x
    Assert-Status 'VISIBLE=FALSE' # Regression: swallowed X used to dispatch Toggle.
    & $keys shift+x shift+x shift+g shift+m
    Assert-Status 'VISIBLE=FALSE'
    if ((& $cli status) -ne $lockedStatus) { throw 'A disabled shortcut changed the locked state' }
    & $keys shift+k+x
    Assert-Status 'VISIBLE=TRUE'
    Assert-Status 'LOCKED=FALSE'
    & $keys shift+k
    Assert-Status 'VISIBLE=FALSE'
    & $keys shift+x+k # Reverse unlock order must work too.
    Assert-Status 'VISIBLE=TRUE'
    & $keys shift+x
    Assert-Status 'VISIBLE=FALSE' # Normal toggle works after unlock.
    & $keys shift+x
    Assert-Status 'VISIBLE=TRUE'
    Write-Output 'lock_hotkey_runtime_test: all checks passed'
} finally {
    & $keys shift+k+x
    & $cli show
}
