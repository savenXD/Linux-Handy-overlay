<#
.SYNOPSIS
  Builds System Updater in Release configuration and stages files into windows/dist/ for packaging.
#>
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$WindowsDir = Split-Path -Parent $ScriptDir
$BuildDir = Join-Path $WindowsDir "build"
$DistDir = Join-Path $WindowsDir "dist"

Write-Host "=== Configuring Release build ==="
cmake -S $WindowsDir -B $BuildDir -A x64 -DCRONQ_WEBVIEW2=ON -DCRONQ_LM_VULKAN=ON
if ($LASTEXITCODE -ne 0) { throw "CMake configuration failed ($LASTEXITCODE)" }

Write-Host "=== Building Release target ==="
cmake --build $BuildDir --config Release
if ($LASTEXITCODE -ne 0) { throw "CMake build failed ($LASTEXITCODE)" }

$ReleaseBin = Join-Path $BuildDir "Release"
if (-not (Test-Path $ReleaseBin)) {
    # MinGW or single-config build fallback
    $ReleaseBin = $BuildDir
}

$UiSrc = Join-Path $ReleaseBin "ui"
foreach ($name in @('system-updater-cli.exe', 'system-updater.exe', 'WebView2Loader.dll', 'ui\index.html', 'ui\cronq.css', 'ui\cronq.js', 'ui\lab.html', 'ui\lm.css', 'ui\lm.js', 'ui\hardware.js', 'ui\hardware.css', 'lm-runtime\llama-server.exe', 'lm-runtime\LICENSE-llama.cpp')) {
    if (-not (Test-Path (Join-Path $ReleaseBin $name) -PathType Leaf)) { throw "Missing build payload: $name" }
}

Write-Host "=== Staging distribution directory: $DistDir ==="
$StagingDir = Join-Path $BuildDir 'staging-dist'
if (Test-Path $StagingDir) { Remove-Item -Recurse -Force $StagingDir }
New-Item -ItemType Directory -Path $StagingDir | Out-Null
foreach ($name in @('system-updater-cli.exe', 'system-updater.exe', 'WebView2Loader.dll')) {
    Copy-Item (Join-Path $ReleaseBin $name) -Destination $StagingDir -Force
}
Copy-Item -Path $UiSrc -Destination (Join-Path $StagingDir 'ui') -Recurse -Force
$LmStage = Join-Path $StagingDir 'lm-runtime'
New-Item -ItemType Directory -Path $LmStage | Out-Null
foreach ($name in @('llama-server.exe', 'LICENSE-llama.cpp')) {
    Copy-Item (Join-Path $ReleaseBin "lm-runtime\$name") -Destination $LmStage
}
Copy-Item -Path (Join-Path $ReleaseBin 'lm-runtime\vulkan') -Destination $LmStage -Recurse -Force
$VulkanEngine = Join-Path $LmStage 'vulkan\llama-server.exe'
if (-not (Test-Path $VulkanEngine -PathType Leaf)) { throw 'Missing bundled Vulkan engine' }
& $VulkanEngine --version
if ($LASTEXITCODE -ne 0) { throw "Staged Vulkan engine failed to start ($LASTEXITCODE)" }
& (Join-Path $LmStage 'llama-server.exe') --version
if ($LASTEXITCODE -ne 0) { throw "Staged local engine failed to start ($LASTEXITCODE)" }
if (Test-Path $DistDir) { Remove-Item -Recurse -Force $DistDir }
Move-Item -Path $StagingDir -Destination $DistDir
Write-Host "Distribution staged successfully at: $DistDir"
Get-ChildItem -Path $DistDir
