# Build NuFinish for Windows (run on a Windows machine with Visual Studio 2022).
#
# Prerequisite: Visual Studio 2022 with the "Desktop development with C++"
# workload installed (provides MSVC + the Windows SDK). No other tools needed:
# JUCE sits next to this project in ..\JUCE (the GitHub workflow clones it
# there; for a local build, clone https://github.com/juce-framework/JUCE
# into ..\JUCE first).
#
# Usage (PowerShell, from this folder):
#   .\build-windows.ps1
#
# Output (Release):
#   build-windows\NuFinish_artefacts\Release\NuFinish.exe
#
# NuFinish is a LOCAL standalone app: it decodes, analyses and masters
# entirely on the user's machine. Nothing is uploaded, ever.

$ErrorActionPreference = "Stop"

cmake -S . -B build-windows -G "Visual Studio 17 2022" -A x64
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }

cmake --build build-windows --config Release --target NuFinish
if ($LASTEXITCODE -ne 0) { throw "Build failed" }

Write-Host ""
Write-Host "Built:"
Write-Host "  build-windows\NuFinish_artefacts\Release\NuFinish.exe"
Write-Host ""
Write-Host "Run NuFinish.exe to start the app."
