# check.ps1 - gives the scene player's file readers (src\native) damaged copies of the files in every scene.pkg under
# a folder, under the address checker.
# Uses the processor only. Example: tools\native\check.ps1 -Scenes "C:\...\workshop\content\431960" -Out C:\temp\nat
param([Parameter(Mandatory)][string]$Scenes, [Parameter(Mandatory)][string]$Out, [int]$Break = 300)
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot)
New-Item -ItemType Directory -Force $Out | Out-Null
$list = Join-Path $Out 'list.txt'
@(Get-ChildItem $Scenes -Directory | ForEach-Object { Join-Path $_.FullName 'scene.pkg' } | Where-Object { Test-Path -LiteralPath $_ }) | Set-Content $list -Encoding ascii
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$bat = Join-Path $Out 'build.cmd'
@"
@echo off
call "$vs\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
cd /d "$Out"
set SRC="$root\tools\native\natcheck.c" "$root\src\native\pkg.c" "$root\src\native\json.c" "$root\src\native\tex.c"
cl /nologo /utf-8 /W4 /O1 /Zi /MT /fsanitize=address %SRC% /Fe:natbreak.exe >nul || exit /b 1
.\natbreak.exe break list.txt $Break || exit /b 1
"@ | Set-Content $bat -Encoding ascii
$ErrorActionPreference = 'Continue'
cmd /c $bat
if ($LASTEXITCODE) { 'FAILED'; exit 1 }

