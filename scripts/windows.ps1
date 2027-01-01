# Builds build\PitchTrainer.exe. Needs blood, LLVM and the Visual Studio C++ build tools.
$ErrorActionPreference = 'Stop'
Set-Location (Join-Path $PSScriptRoot '..')
New-Item -ItemType Directory -Force build | Out-Null
blood build pitch_trainer.main -o build\PitchTrainer.exe
if ($LASTEXITCODE -ne 0) { throw "blood build failed ($LASTEXITCODE)" }
Get-Item build\PitchTrainer.exe
