# Shared by the developer install/uninstall scripts. Wait only for processes from this installation.
function Wait-EclipseJavaExit {
    param(
        [Parameter(Mandatory = $true)][string]$InstallDir,
        [ValidateRange(0, 300)][int]$TimeoutSeconds = 15
    )
    $deadline = [DateTime]::UtcNow.AddSeconds($TimeoutSeconds)
    while ($true) {
        $running = @(Get-Process -Name 'eclipse-java','eclipse-java-cli' -ErrorAction SilentlyContinue | Where-Object {
            try {
                $candidatePath = $_.Path
                $candidatePath -and
                    ([IO.Path]::GetDirectoryName($candidatePath).TrimEnd('\') -ieq $InstallDir.TrimEnd('\'))
            } catch { $false } # A process may exit while its path is being queried.
        })
        if ($running.Count -eq 0) { return }
        if ([DateTime]::UtcNow -ge $deadline) {
            throw "Eclipse Java is still running from $InstallDir. Close it before continuing."
        }
        Start-Sleep -Milliseconds 100
    }
}
