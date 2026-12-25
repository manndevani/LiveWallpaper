# shaders.ps1 - prepares and compiles every shader that the scenes under a folder ask for, with the C code (src\native).
# Uses the processor only: it draws nothing. The list of what the scenes ask for comes from the browser player, run in
# node with a pretend graphics card (shaderjobs.js, about 2 minutes); -Record makes it anew.
# Example: tools\native\shaders.ps1 -Scenes "C:\...\workshop\content\431960" -Out C:\temp\nat
param([Parameter(Mandatory)][string]$Scenes, [Parameter(Mandatory)][string]$Out, [switch]$Record, [int]$Break = 3, [string[]]$More = @())
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot)
New-Item -ItemType Directory -Force $Out | Out-Null
$list = Join-Path $Out 'list.txt'; $jobs = Join-Path $Out 'jobs'
@(Get-ChildItem $Scenes -Directory | ForEach-Object { Join-Path $_.FullName 'scene.pkg' } | Where-Object { Test-Path -LiteralPath $_ }) | Set-Content $list -Encoding ascii
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$bat = Join-Path $Out 'shaders.cmd'
@"
@echo off
call "$vs\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
cd /d "$Out"
if not "%~1"=="" goto run
cl /nologo /utf-8 /O2 /W4 "$root\tools\native\natshader.c" "$root\src\native\pkg.c" "$root\src\native\json.c" "$root\src\native\prep.c" "$root\src\native\shader.c" /Fe:natshader.exe d3dcompiler.lib || exit /b 1
cl /nologo /utf-8 /O1 /Zi /MT /fsanitize=address "$root\tools\native\natshader.c" "$root\src\native\pkg.c" "$root\src\native\json.c" "$root\src\native\prep.c" "$root\src\native\shader.c" /Fe:natshbreak.exe d3dcompiler.lib >nul || exit /b 1
exit /b 0
:run
%*
"@ | Set-Content $bat -Encoding ascii
$ErrorActionPreference = 'Continue'
cmd /c $bat
if ($LASTEXITCODE) { 'FAILED'; exit 1 }
node "$root\tools\native\basepack.js" "$Out\base.pkg"
if ($Record -or -not (Test-Path $jobs)) { node "$root\tools\native\shaderjobs.js" $list $jobs }
& "$Out\natshader.exe" $list $jobs "$Out\base.pkg" "info=$Out\info.txt" @More
$bad = $LASTEXITCODE
node "$root\tools\native\shaderinfo.js" $list "$Out\info.txt"
if ($LASTEXITCODE) { $bad = 1 }
cmd /c "$bat" .\natshbreak.exe list.txt jobs base.pkg break=$Break
if ($LASTEXITCODE) { $bad = 1 }
exit $bad
