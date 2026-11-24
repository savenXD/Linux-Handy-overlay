<#
.SYNOPSIS
  Developer installation script for System Updater (Windows).
  Mirrors Linux install.sh. Installs to %LOCALAPPDATA%\Programs\System Updater.
#>
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
. (Join-Path $ScriptDir 'process.ps1')
$ProjectDir = Split-Path -Parent $ScriptDir
$BinDir = @('dist', 'build\Release', 'build', 'build-mingw') |
    ForEach-Object { Join-Path $ProjectDir $_ } |
    Where-Object { Test-Path (Join-Path $_ 'system-updater-cli.exe') } | Select-Object -First 1
if (-not $BinDir) { throw "Build output not found. Run make-dist.ps1 first." }

if (-not (Test-Path (Join-Path $BinDir "system-updater-cli.exe"))) {
    Write-Error "Build output not found. Please build System Updater or run make-dist.ps1 first."
    exit 1
}

foreach ($name in @('system-updater-cli.exe', 'system-updater.exe', 'WebView2Loader.dll', 'ui\index.html', 'ui\cronq.css', 'ui\cronq.js', 'ui\lab.html', 'ui\lm.css', 'ui\lm.js', 'lm-runtime\llama-server.exe')) {
    if (-not (Test-Path (Join-Path $BinDir $name) -PathType Leaf)) { throw "Missing build payload: $name" }
}

$InstallDir = Join-Path $env:LOCALAPPDATA "Programs\System Updater"
Write-Host "Installing System Updater to: $InstallDir"

# Stop existing instance if running
$OldExe = Join-Path $InstallDir "system-updater-cli.exe"
if (Test-Path $OldExe) {
    Write-Host "Stopping running instance..."
    try {
        & $OldExe kill | Out-Null
    } catch {
        # Ignore errors during stop
    }
}

Wait-SystemUpdaterExit -InstallDir $InstallDir

# Create installation directory
if (-not (Test-Path $InstallDir)) {
    New-Item -ItemType Directory -Path $InstallDir -Force | Out-Null
}

# Copy executables and libraries
Copy-Item (Join-Path $BinDir "system-updater-cli.exe") -Destination $InstallDir -Force
Copy-Item (Join-Path $BinDir "system-updater.exe") -Destination $InstallDir -Force

$LoaderDll = Join-Path $BinDir "WebView2Loader.dll"
if (Test-Path $LoaderDll) {
    Copy-Item $LoaderDll -Destination $InstallDir -Force
}


# Copy UI folder
$UiSrc = Join-Path $BinDir "ui"
if (-not (Test-Path (Join-Path $UiSrc "index.html"))) { throw "Built UI assets missing" }
if (Test-Path $UiSrc) {
    $UiDest = Join-Path $InstallDir "ui"
    if (Test-Path $UiDest) { Remove-Item -Recurse -Force $UiDest }
    Copy-Item -Path $UiSrc -Destination $UiDest -Recurse -Force
}

# Refresh the bundled model engine (a nested directory must not be copied into itself on upgrade).
$LmDest = Join-Path $InstallDir 'lm-runtime'
if (Test-Path $LmDest) { Remove-Item -Recurse -Force $LmDest }
Copy-Item -Path (Join-Path $BinDir 'lm-runtime') -Destination $LmDest -Recurse -Force

# Create Start Menu shortcut
$StartMenuDir = [Environment]::GetFolderPath('Programs')
$ShortcutPath = Join-Path $StartMenuDir "System Updater.lnk"
$WshShell = New-Object -ComObject WScript.Shell
$Shortcut = $WshShell.CreateShortcut($ShortcutPath)
$Shortcut.TargetPath = Join-Path $InstallDir "system-updater.exe"
$Shortcut.WorkingDirectory = $InstallDir
$Shortcut.Description = "System Updater - Always-on-top overlay"
$Shortcut.Save()
Write-Host "Created Start Menu shortcut: $ShortcutPath"

# Configure Autostart Run key
$RunKey = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Run"
if (-not (Test-Path $RunKey)) { New-Item -Path $RunKey | Out-Null }
$OverlayCmd = "`"$InstallDir\system-updater.exe`" --supervise"
Set-ItemProperty -Path $RunKey -Name "System Updater" -Value $OverlayCmd
Write-Host "Configured autostart in HKCU Run key."

# Add to user PATH if not present
$UserEnvKey = "HKCU:\Environment"
$CurrentPath = [Environment]::GetEnvironmentVariable('Path', 'User')
if (-not $CurrentPath) { $CurrentPath = "" }
if ($InstallDir -notin @($CurrentPath.Split(';') | ForEach-Object { $_.Trim().TrimEnd('\') })) {
    $NewPath = if ($CurrentPath -eq "") { $InstallDir } else { "$CurrentPath;$InstallDir" }
    [Environment]::SetEnvironmentVariable('Path', $NewPath, 'User')
    Write-Host "Added $InstallDir to user PATH."
}

# Launch the installed app
$TargetExe = Join-Path $InstallDir "system-updater.exe"
Write-Host "Launching System Updater..."
Start-Process -FilePath $TargetExe

Write-Host "System Updater installed successfully!"
