# 物理演算のテストを PC 用にビルドして実行する (32X の ROM は不要)
param([string]$ToolchainRoot = 'C:\32X_Toolchain')
$ErrorActionPreference = 'Stop'
$savedPath = $env:PATH
Push-Location $PSScriptRoot
try {
    $env:PATH = "$(Join-Path $ToolchainRoot 'msys64\mingw64\bin');$savedPath"
    New-Item -ItemType Directory -Force build | Out-Null
    & g++.exe -std=c++20 -O2 -Wall -Wextra tests/physics_test.cpp src/physics.cpp src/scenes.cpp src/fixed.cpp -o build/physics_test.exe
    if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
    & ./build/physics_test.exe
    if ($LASTEXITCODE -ne 0) { throw 'Physics test failed' }
} finally {
    $env:PATH = $savedPath
    Pop-Location
}
