<#
.SYNOPSIS
  Compila, testa e empacota o PSMoveServiceExGateway no Windows.

.DESCRIPTION
  1. Confere Git, CMake e Visual Studio 2022 (com "Desenvolvimento para desktop com C++").
  2. Usa o vcpkg em $env:VCPKG_ROOT ou baixa um em .\.vcpkg (primeira vez demora alguns minutos).
  3. Configura com o preset windows-x64, compila, roda os testes e gera dist\*.zip.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File scripts\windows\build.ps1
  powershell -ExecutionPolicy Bypass -File scripts\windows\build.ps1 -SkipTests
#>
param(
    [switch]$SkipTests,
    [switch]$Clean
)

$ErrorActionPreference = "Stop"
$Root = Resolve-Path (Join-Path $PSScriptRoot "..\..")
Set-Location $Root

function Need($cmd, $hint) {
    if (-not (Get-Command $cmd -ErrorAction SilentlyContinue)) {
        Write-Host "[ERRO] '$cmd' nao encontrado. $hint" -ForegroundColor Red
        exit 1
    }
}

Need git   "Instale o Git: https://git-scm.com/download/win"
Need cmake "Instale o CMake 3.21+ (https://cmake.org/download/) ou use o 'Developer PowerShell for VS 2022'."

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere) -or -not (& $vswhere -latest -version "[17.0,18.0)" -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath)) {
    Write-Host "[ERRO] Visual Studio 2022 com C++ nao encontrado." -ForegroundColor Red
    Write-Host "       Instale o 'Build Tools for Visual Studio 2022' com a carga 'Desenvolvimento para desktop com C++'."
    exit 1
}

if (-not $env:VCPKG_ROOT -or -not (Test-Path (Join-Path $env:VCPKG_ROOT "vcpkg.exe"))) {
    $local = Join-Path $Root ".vcpkg"
    if (-not (Test-Path (Join-Path $local "vcpkg.exe"))) {
        Write-Host "==> Baixando vcpkg em $local"
        if (-not (Test-Path $local)) { git clone https://github.com/microsoft/vcpkg $local }
        & (Join-Path $local "bootstrap-vcpkg.bat") -disableMetrics
    }
    $env:VCPKG_ROOT = $local
}
Write-Host "==> vcpkg: $env:VCPKG_ROOT"

if ($Clean -and (Test-Path "build\windows-x64")) { Remove-Item -Recurse -Force "build\windows-x64" }

Write-Host "==> Configurando"
cmake --preset windows-x64
if ($LASTEXITCODE) { exit $LASTEXITCODE }

Write-Host "==> Compilando"
cmake --build --preset windows-x64
if ($LASTEXITCODE) { exit $LASTEXITCODE }

if (-not $SkipTests) {
    Write-Host "==> Testando"
    ctest --preset windows-x64
    if ($LASTEXITCODE) { Write-Host "[ERRO] Algum teste falhou." -ForegroundColor Red; exit $LASTEXITCODE }
}

$version = (Select-String -Path CMakeLists.txt -Pattern 'VERSION (\d+\.\d+\.\d+)' | Select-Object -First 1).Matches[0].Groups[1].Value
$name = "PSMoveServiceExGateway-$version-win64"
$stage = Join-Path $Root "dist\$name"
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
Write-Host "==> Empacotando em dist\$name.zip"
cmake --install build\windows-x64 --config Release --prefix $stage
if ($LASTEXITCODE) { exit $LASTEXITCODE }
$zip = Join-Path $Root "dist\$name.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path "$stage\*" -DestinationPath $zip
Write-Host "Pronto: $zip" -ForegroundColor Green
