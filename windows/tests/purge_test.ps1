# Exercises the native kill-switch purge (eclipse-java-cli.exe --purge / --purge-dry-run).
# The dry run is safe anywhere. The real run only happens on CI: it stops processes named eclipse-java*/eclipse-java
# and edits the real HKCU registry, so it never runs on a developer PC.
param([string]$BinDir = (Join-Path $PSScriptRoot '../build/Release'))
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$exe = Join-Path $BinDir 'eclipse-java-cli.exe'
if (-not (Test-Path $exe)) { throw "eclipse-java-cli.exe not found in $BinDir" }
$root = Join-Path ([IO.Path]::GetTempPath()) ("eclipse-java-purge-test-" + [guid]::NewGuid().ToString('N'))
$local = Join-Path $root 'Local'; $roaming = Join-Path $root 'Roaming'; $temp = Join-Path $root 'Temp'
$install = Join-Path $local 'Programs\Eclipse Java'
$portable = Join-Path $root 'Portable'
foreach ($d in $install, (Join-Path $local 'eclipse-java\webview'), (Join-Path $roaming 'eclipse-java'), $temp, $portable) {
    New-Item -ItemType Directory -Path $d -Force | Out-Null
}
Set-Content (Join-Path $install 'eclipse-java.exe') 'x'
Set-Content (Join-Path $local 'eclipse-java\webview\login.db') 'secret'
Set-Content (Join-Path $roaming 'eclipse-java\config.ini') 'x'
Set-Content (Join-Path $portable 'eclipse-java-cli.exe') 'x'
Set-Content (Join-Path $portable 'notes.txt') 'keep me'

$saved = @{ L = $env:LOCALAPPDATA; R = $env:APPDATA; T = $env:TEMP }
try {
    $env:LOCALAPPDATA = $local; $env:APPDATA = $roaming; $env:TEMP = $temp

    $out = & $exe --purge-dry-run $install | Out-String
    if ($out -notmatch [regex]::Escape((Join-Path $local 'eclipse-java'))) { throw "dry run did not list the data dir:`n$out" }
    if ($out -notmatch [regex]::Escape($install)) { throw "dry run did not list the install dir:`n$out" }
    if (-not (Test-Path (Join-Path $local 'eclipse-java\webview\login.db'))) { throw 'dry run deleted data' }
    if (-not (Test-Path $install)) { throw 'dry run deleted the install dir' }
    Write-Output 'PASS: dry run reports removals and deletes nothing'

    $out = & $exe --purge-dry-run $portable | Out-String
    if ($out -notmatch [regex]::Escape((Join-Path $portable 'eclipse-java-cli.exe'))) { throw "portable: own file not listed:`n$out" }
    if ($out -match 'notes\.txt') { throw "portable: would delete an unrelated file:`n$out" }
    if ($out -match ('would delete ' + [regex]::Escape($portable) + '\r?\n')) { throw "portable: would delete the folder:`n$out" }
    Write-Output 'PASS: portable folder keeps unrelated files'

    if ($env:CI -eq 'true') {
        $copy = Join-Path $temp 'eclipse-java-purge-test.exe'   # the purge deletes the copy it runs from
        Copy-Item $exe $copy
        & $copy --purge $install 0 | Out-Null
        foreach ($p in $install, (Join-Path $local 'eclipse-java'), (Join-Path $roaming 'eclipse-java')) {
            if (Test-Path $p) { throw "not removed: $p" }
        }
        Write-Output 'PASS: install dir and all data directories are removed'
    }
} finally {
    $env:LOCALAPPDATA = $saved.L; $env:APPDATA = $saved.R; $env:TEMP = $saved.T
    Remove-Item -Recurse -Force $root -ErrorAction SilentlyContinue
}
