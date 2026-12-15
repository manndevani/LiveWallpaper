# Checks livewall's own base files (src/scene/base.js) against Wallpaper Engine's: each scene is drawn
# twice by livewall at the same moment, once with Wallpaper Engine's assets folder and once with our
# files used first, and the two frames are scored (metrics.cs). No Wallpaper Engine window is opened.
#
#   powershell -File tools\scenetest\basecheck.ps1 -Scenes <folder>[,<folder>...] -Out <folder> [-Which <regex>]
#     -Scenes  scene folders (each with project.json), or folders holding such folders
#     -Out     where the pictures and results.csv go
#     -Which   only our files whose path matches this regular expression (default: all of them)
#     -Mode    prefer (default): ours first, Wallpaper Engine's folder for the rest;
#              only: Wallpaper Engine's folder left out entirely (base=1)
#     -Seconds scene time of the frame (default 3); -Width/-Height (default 640x360)
#
# Each run's player report (scene log line) is kept: fromBase = how many of our files it used,
# fromAssets = how many it still took from Wallpaper Engine's folder, missing = what it could find nowhere.
param([string[]]$Scenes, [string]$Out, [string]$Which = '', [ValidateSet('prefer', 'only')][string]$Mode = 'prefer',
      [string]$Exe = '', [double]$Seconds = 3, [int]$Width = 640, [int]$Height = 360)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
if (-not $Exe) { $Exe = Join-Path $here '..\..\build\livewall.exe' }
$Exe = (Resolve-Path $Exe).Path
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing -Path (Join-Path $here 'metrics.cs')
$log = Join-Path $env:APPDATA 'livewall\livewall.log'

$list = @()
foreach ($s in $Scenes) {
  if (Test-Path (Join-Path $s 'project.json')) { $list += (Resolve-Path $s).Path }
  else { Get-ChildItem $s -Directory | Where-Object { Test-Path (Join-Path $_.FullName 'project.json') } | ForEach-Object { $list += $_.FullName } }
}
$list = $list | Where-Object { (Get-Content -Raw -Encoding UTF8 (Join-Path $_ 'project.json') | ConvertFrom-Json).type -eq 'scene' }

$inv = [Globalization.CultureInfo]::InvariantCulture
# One run; returns the player's report as logged (or '' if none).
function Render([string]$dir, [string]$options, [string]$png) {
  $before = if (Test-Path $log) { (Get-Item $log).Length } else { 0 }
  $cmd = '-scenetest "{0}" "{1}" {2} {3} {4} "{5}"' -f (Join-Path $dir 'project.json'), $png, $Width, $Height, $Seconds.ToString('0.###', $inv), $options
  if ($env:LW_DEBUG) { Write-Host $cmd }
  $p = Start-Process $Exe -ArgumentList $cmd -PassThru
  if (-not $p.WaitForExit(90000)) { $p.Kill(); return $null }
  if ($p.ExitCode -ne 0 -or -not (Test-Path $png)) { return $null }
  # The log is UTF-16 or UTF-8 depending on the writer; read the new part as text either way.
  $fs = [IO.File]::Open($log, 'Open', 'Read', 'ReadWrite')
  if ($fs.Length -lt $before) { $before = 0 } # the log was started afresh during the run
  $fs.Seek($before, 'Begin') | Out-Null
  $bytes = New-Object byte[] ($fs.Length - $before); $fs.Read($bytes, 0, $bytes.Length) | Out-Null; $fs.Close()
  $text = [Text.Encoding]::UTF8.GetString($bytes) -replace "`0", ''
  $m = [regex]::Match($text, "scene player's report: (.*)")
  if ($m.Success) { return $m.Groups[1].Value.Trim() } else { return '' }
}
function Count([string]$report, [string]$key) {
  $m = [regex]::Match($report, '\\?"' + $key + '\\?":(\d+)'); if ($m.Success) { [int]$m.Groups[1].Value } else { -1 }
}

$ours = if ($Mode -eq 'only') { 'base=1' } else { 'base=prefer' + $(if ($Which) { '&basewhich=' + [uri]::EscapeDataString($Which) } else { '' }) }
$rows = @()
foreach ($dir in $list) {
  $id = Split-Path -Leaf $dir
  # The same clock for both runs, so scenes that follow the time of day match.
  $clock = [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds()
  $we = Join-Path $Out "$id-we.png"; $lw = Join-Path $Out "$id-ours.png"
  $ra = Render $dir "clock=$clock" $we
  $rb = Render $dir "clock=$clock&$ours" $lw
  $row = [ordered]@{ scene = $id; mae = ''; over10 = ''; fromBase = (Count $rb 'fromBase'); fromAssets = (Count $rb 'fromAssets'); missing = ''; error = '' }
  if ($null -eq $ra -or $null -eq $rb) { $row.error = 'render failed' }
  else {
    $r = [SceneMetrics]::Compare($we, $lw)
    $row.mae = $r.Mae.ToString('0.000', $inv); $row.over10 = $r.Over10.ToString('0.0000', $inv)
    $mm = [regex]::Match($rb, 'missing\\?":\{([^}]*)\}'); if ($mm.Success) { $row.missing = $mm.Groups[1].Value -replace '\\"', '' }
    # Errors only ours has (the log cuts long reports short, so a list may have no end): a shader or
    # script that fails with our files and not with Wallpaper Engine's.
    $errs = { param($t) @([regex]::Matches($t, '(shader failed|script failed|shaderErrors|scriptErrors)[^,\]}]*') | ForEach-Object { $_.Value -replace '\\"', '' }) }
    $new = @(& $errs $rb | Where-Object { (& $errs $ra) -notcontains $_ })
    if ($new) { $row.error = ($new | Select-Object -Unique) -join '; ' }
  }
  $rows += [pscustomobject]$row
  Write-Host ('{0,-12} mae {1,7} over10 {2,7} base {3,3} assets {4,3} {5} {6}' -f $id, $row.mae, $row.over10, $row.fromBase, $row.fromAssets, $row.missing, $row.error)
}
$rows | Export-Csv -NoTypeInformation -Encoding UTF8 (Join-Path $Out 'results.csv')
$same = @($rows | Where-Object { $_.mae -ne '' -and [double]::Parse($_.mae, $inv) -eq 0 }).Count
Write-Host "$same of $($rows.Count) scenes pixel-identical; results in $Out\results.csv"
