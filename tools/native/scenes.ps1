# scenes.ps1 - builds the scene player as a program of its own (natscene.exe) and draws Steam scenes with it, one at a
# time, with a pause until the PC is cool. -Against: the folder of an earlier run (before a change), whose pictures these
# are compared with. With -Break it draws nothing, but opens damaged copies under the address checker. No -Ids: only builds.
# Example: tools\native\scenes.ps1 -Scenes "C:\...\workshop\content\431960" -Ids 1582915184,3299228616 -Out C:\temp\scn
param([string]$Scenes, [string[]]$Ids = @(), [Parameter(Mandatory)][string]$Out,
      [double]$At = 4, [int]$Width = 1280, [int]$Height = 720, [int]$Coolest = 65, [int]$Break = 0, [string]$Against = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot)
foreach ($d in 'plain', 'shaders') { New-Item -ItemType Directory -Force (Join-Path $Out $d) | Out-Null }
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$files = ('pkg json tex art prep shader maths values anim sound base material figure model light video work particles text script layers song noise scene' -split ' ' | ForEach-Object { "`"$root\src\native\$_.c`"" }) -join ' '
# What build.bat made of QuickJS and FreeType, and how it sets FreeType up.
$third = "`"$root\build\third\quickjs.lib`" `"$root\build\third\freetype.lib`""
$ft = "`"/DFT_CONFIG_OPTIONS_H=<ftoption_lw.h>`" `"/DFT_CONFIG_MODULES_H=<ftmodule_lw.h>`" `"/DFT_CONFIG_STANDARD_LIBRARY_H=<ftstdlib_lw.h>`" /I`"$root\tools\freetype`" /I`"$root\third_party\freetype\include`""
$bat = Join-Path $Out 'scenes.cmd'
@"
@echo off
call "$vs\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
cd /d "$Out"
if not "%~1"=="" goto run
cl /nologo /utf-8 /O2 /W4 /wd4201 /wd4204 /wd4221 /wd4706 $ft "$root\tools\native\natscene.c" $files "$root\src\native\gfx_d3d11.c" "$root\src\native\clip_mf.c" "$root\src\native\voice_mf.c" $third /Fe:natscene.exe /link d3d11.lib dxgi.lib ole32.lib windowscodecs.lib psapi.lib user32.lib mfplat.lib mfreadwrite.lib mfuuid.lib || exit /b 1
cl /nologo /utf-8 /O1 /Zi /MT /fsanitize=address $ft "$root\tools\native\scenebreak.c" $files $third /Fe:scenebreak.exe >nul || exit /b 1
exit /b 0
:run
%*
"@ | Set-Content $bat -Encoding ascii
cmd /c $bat
if ($LASTEXITCODE) { 'FAILED'; exit 1 }
$random = Join-Path $root 'src\scene\base_random.bin'
node "$root\tools\native\basepack.js" "$Out\base.pkg"
foreach ($id in $Ids) { node "$root\tools\native\plain.js" "$Scenes\$id" "$Out\plain\$id" }
if ($Break) {
    $env:FONTS = Join-Path $env:windir 'Fonts'
    $all = $Ids | ForEach-Object { (Get-ChildItem "$Out\plain\$_\*.pkg").FullName }
    cmd /c $bat .\scenebreak.exe base.pkg $random $Break 1 @all
    exit $LASTEXITCODE
}
Add-Type -AssemblyName System.Drawing
Add-Type @'
public static class Pictures {
    public static string Compare(byte[] a, byte[] b) {
        int most = 0, over = 0; long sum = 0;
        for (int i = 0; i < a.Length; i++) { int d = System.Math.Abs(a[i] - b[i]); if (d > most) most = d; if (d > 3) over++; sum += d; }
        return "most " + most + " of 255, mean " + ((double)sum / a.Length).ToString("0.000") + ", over 3: " + (100.0 * over / a.Length).ToString("0.00") + "%";
    }
}
'@
function Read-Picture([string]$path) {
    $p = [Drawing.Bitmap]::new($path); $n = $p.Width * $p.Height * 4; $b = [byte[]]::new($n)
    $d = $p.LockBits([Drawing.Rectangle]::new(0, 0, $p.Width, $p.Height), 1, [Drawing.Imaging.PixelFormat]::Format32bppArgb)
    [Runtime.InteropServices.Marshal]::Copy($d.Scan0, $b, 0, $n); $p.UnlockBits($d); $p.Dispose(); , $b
}
$smi = Get-Command nvidia-smi -ErrorAction SilentlyContinue
function Wait-Cool {
    for ($i = 0; $smi -and $i -lt 40; $i++) { if ([int](nvidia-smi --query-gpu=temperature.gpu --format=csv,noheader | Select-Object -First 1) -lt $Coolest) { return }; Start-Sleep 5 }
    if ($smi) { throw 'The graphics card stays too warm; stopped.' }
}
$at = $At.ToString([Globalization.CultureInfo]::InvariantCulture)
foreach ($id in $Ids) {
    Wait-Cool
    & "$Out\natscene.exe" "$Out\plain\$id" "$Out\base.pkg" $random "$Out\$id.png" $Width $Height $at "shaders=$Out\shaders\$id" gpu=high
    if ($Against) { "$id " + [Pictures]::Compare((Read-Picture "$Out\$id.png"), (Read-Picture "$Against\$id.png")) }
}
