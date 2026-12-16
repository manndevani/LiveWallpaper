# Scene regression test: each Wallpaper Engine scene drawn by Wallpaper Engine and by livewall, scored
# with fixed formulas (metrics.cs). Needs Wallpaper Engine installed; it only opens a scene in a
# window of its own (-playInWindow) and closes it again, and never changes its settings.
#
#   powershell -File tools\scenetest\scenetest.ps1 -Scenes <folder>[,<folder>...] -Out <folder>
#     -Scenes   scene folders (each with project.json), or folders holding such folders
#     -Out      where the pictures and results.csv / results.md go
#     -Exe      livewall.exe with -scenetest (default: build\livewall.exe)
#     -Wait     seconds Wallpaper Engine shows the scene before it is captured (default 8)
#     -MoreOptions  more player options for a second livewall frame at the same time, scored too (MAE opt),
#               e.g. 'base=1': drawn with livewall's own base files only (docs/BASE_FILES.md)
#
# Per scene:
#   1. Wallpaper Engine shows it in a window (asked for Width x Height; see below) and one frame is
#      captured, with the clock (ms since 1970) and the cursor's place on the window. Then it shows the
#      scene a second time, and of the frames captured from 1 s before to 1 s after the same moment the
#      one closest to the first run is kept (the floor).
#   2. livewall draws it at the same size, with the same clock and cursor (livewall -scenetest).
#      Wallpaper Engine's scene time isn't known (its loading time varies), so it is found as the time
#      with the smallest mean difference: 0.5 s steps over [Wait - 6, Wait + 0.5], then 0.05 s steps
#      around the best.
#   3. Scores (metrics.cs): MAE, RMSE, PSNR, SSIM, Over10 between livewall and Wallpaper Engine's first
#      run, and the same between Wallpaper Engine's two runs (the floor: random particles and timing
#      differ from run to run in Wallpaper Engine too, so livewall can't be expected to come closer).
#      livewall's frame is also scored against the second run (MAE 2): a random event (a light shaft,
#      a meteor) seen in one run only can leave livewall looking like the other run (1851524277).
#   Verdict, on the lower of MAE and MAE 2: "same" if <= 2.5; "within floor" if <= the floor's MAE;
#   otherwise "differs".
#   4. For a scene that is not "same": diff.png (|WE - livewall| x 4, as grey) and the worst cells of an
#      8 x 5 grid ("Worst": column,row=MAE, from the top left), and livewall drawn again with two other
#      random seeds (seed=1, seed=2) at the same time ("Seeds": their lower MAE each). "Random" says
#      whether one of them reaches the verdict "same" or "within floor": then the gap is random
#      particles, not a drawing fault.
param([string[]]$Scenes, [string]$Out, [string]$Exe = '', [int]$Wait = 8, [string]$MoreOptions = '', [int]$Width = 1280, [int]$Height = 720)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
if (-not $Exe) { $Exe = Join-Path $here '..\..\build\livewall.exe' }
$Exe = (Resolve-Path $Exe).Path
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path

# Scenes with a "now playing" widget show whatever Windows lists as playing, and livewall's test run has
# nothing playing: a song, or a browser tab that played sound (it stays listed after the page is left),
# shows up as a difference (FINDINGS.md 2026-12-14). Say so before the run.
try {
  Add-Type -AssemblyName System.Runtime.WindowsRuntime
  $asTask = ([System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object { $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' })[0]
  $mgrType = [Windows.Media.Control.GlobalSystemMediaTransportControlsSessionManager, Windows.Media.Control, ContentType = WindowsRuntime]
  $task = $asTask.MakeGenericMethod($mgrType).Invoke($null, @($mgrType::RequestAsync())); $task.Wait(5000) | Out-Null
  $playing = @($task.Result.GetSessions() | ForEach-Object { $_.SourceAppUserModelId })
  if ($playing.Count) { Write-Warning "Windows lists media as playing ($($playing -join ', ')): scenes that show what is playing will differ. Close it first." }
} catch { }

Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing -Path (Join-Path $here 'metrics.cs')
Add-Type -ReferencedAssemblies System.Drawing @"
using System; using System.Drawing; using System.Drawing.Imaging; using System.Runtime.InteropServices;
public static class WeWin {
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr FindWindow(string c, string t);
  [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] static extern bool GetCursorPos(out POINT p);
  [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr h, IntPtr dc, uint f);
  [DllImport("user32.dll")] static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr h, ref POINT p);
  struct RECT { public int L, T, R, B; } struct POINT { public int X, Y; }
  public static IntPtr Find(string title) { return FindWindow(null, title); }
  // The client area in screen coordinates: Wallpaper Engine's window keeps a frame and a title bar.
  static RECT Client(IntPtr h) {
    RECT c; GetClientRect(h, out c); POINT o = new POINT(); ClientToScreen(h, ref o);
    c.L += o.X; c.R += o.X; c.T += o.Y; c.B += o.Y; return c;
  }
  // The cursor as a fraction of the client area (it may lie outside 0..1).
  public static double[] Cursor(IntPtr h) {
    RECT r = Client(h); POINT p; GetCursorPos(out p);
    return new double[] { (p.X - r.L) / (double)(r.R - r.L), (p.Y - r.T) / (double)(r.B - r.T) };
  }
  // The client area only, as a PNG; returns its size.
  public static string Capture(IntPtr h, string path) {
    RECT r; GetWindowRect(h, out r); RECT c = Client(h);
    using (var b = new Bitmap(r.R - r.L, r.B - r.T, PixelFormat.Format32bppArgb)) {
      using (var g = Graphics.FromImage(b)) { IntPtr dc = g.GetHdc(); PrintWindow(h, dc, 2); g.ReleaseHdc(dc); }
      using (var inner = b.Clone(new Rectangle(c.L - r.L, c.T - r.T, c.R - c.L, c.B - c.T), PixelFormat.Format32bppArgb))
        inner.Save(path, ImageFormat.Png);
    }
    return (c.R - c.L) + "x" + (c.B - c.T);
  }
  public static void Close(IntPtr h) { PostMessage(h, 0x10, IntPtr.Zero, IntPtr.Zero); }
}
"@

# Wallpaper Engine: Steam's uninstall entry, then Steam's own folder (as src/wefind.c).
function Find-WallpaperEngine {
  foreach ($k in 'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\Steam App 431960',
                 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\Steam App 431960') {
    $d = (Get-ItemProperty $k -ErrorAction SilentlyContinue).InstallLocation
    if ($d -and (Test-Path "$d\wallpaper64.exe")) { return "$d\wallpaper64.exe" }
  }
  $s = (Get-ItemProperty 'HKCU:\Software\Valve\Steam' -ErrorAction SilentlyContinue).SteamPath
  if ($s) { $e = Join-Path $s 'steamapps\common\wallpaper_engine\wallpaper64.exe'; if (Test-Path $e) { return $e } }
  throw 'Wallpaper Engine is not installed'
}
$we = Find-WallpaperEngine

# The scene folders: given ones, or the ones inside given folders.
$list = @()
foreach ($s in $Scenes) {
  if (Test-Path (Join-Path $s 'project.json')) { $list += (Resolve-Path $s).Path }
  else { Get-ChildItem $s -Directory | Where-Object { Test-Path (Join-Path $_.FullName 'project.json') } | ForEach-Object { $list += $_.FullName } }
}
$list = $list | Where-Object { (Get-Content -Raw -Encoding UTF8 (Join-Path $_ 'project.json') | ConvertFrom-Json).type -eq 'scene' }

$inv = [Globalization.CultureInfo]::InvariantCulture
function Render([string]$dir, [double]$t, [string]$options, [string]$png) {
  $cmd = '-scenetest "{0}" "{1}" {2} {3} {4} "{5}"' -f (Join-Path $dir 'project.json'), $png, $script:drawW, $script:drawH, $t.ToString('0.###', $inv), $options
  $p = Start-Process $Exe -ArgumentList $cmd -PassThru
  if (-not $p.WaitForExit(90000)) { $p.Kill(); return $false }
  return ($p.ExitCode -eq 0) -and (Test-Path $png)
}

function Open-WallpaperEngine([string]$dir, [double]$seconds) {
  & $we -control openWallpaper -file (Join-Path $dir 'project.json') -playInWindow 'lwtest' -width $Width -height $Height -borderless
  Start-Sleep -Milliseconds ([int]($seconds * 1000))
  return [WeWin]::Find('lwtest')
}
function Close-WallpaperEngine([IntPtr]$h) {
  [WeWin]::Close($h)
  for ($i = 0; $i -lt 50 -and [WeWin]::Find('lwtest') -ne [IntPtr]::Zero; $i++) { Start-Sleep -Milliseconds 100 }
  Start-Sleep 1
}

$rows = @()
foreach ($dir in $list) {
  $name = Split-Path $dir -Leaf
  $title = (Get-Content -Raw -Encoding UTF8 (Join-Path $dir 'project.json') | ConvertFrom-Json).title
  $o = Join-Path $Out $name
  New-Item -ItemType Directory -Force $o | Out-Null
  Write-Host "== $name  $title"

  # 1. Wallpaper Engine, run 1: the reference frame
  $h = Open-WallpaperEngine $dir $Wait
  if ($h -eq [IntPtr]::Zero) { Write-Host '   Wallpaper Engine showed no window'; continue }
  $ptr = [WeWin]::Cursor($h)
  $clock = [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds()
  $size = [WeWin]::Capture($h, "$o\we_1.png")
  Close-WallpaperEngine $h
  # Run 2, for the floor: frames from 1 s before to 1 s after the same moment, keeping the closest to
  # run 1. Random particles and loading time differ from run to run, so this is how close Wallpaper
  # Engine comes to itself.
  $h = Open-WallpaperEngine $dir ($Wait - 1)
  $floor = $null
  if ($h -ne [IntPtr]::Zero) {
    $end = (Get-Date).AddSeconds(2)
    while ((Get-Date) -lt $end) {
      [WeWin]::Capture($h, "$o\we_try.png") | Out-Null
      $m = [SceneMetrics]::Compare("$o\we_1.png", "$o\we_try.png")
      if (-not $floor -or $m.Mae -lt $floor.Mae) { $floor = $m; Copy-Item "$o\we_try.png" "$o\we_2.png" -Force }
    }
    Remove-Item "$o\we_try.png" -ErrorAction SilentlyContinue
    Close-WallpaperEngine $h
  }
  if (-not $floor) { Write-Host '   Wallpaper Engine showed no window the second time'; continue }
  # Wallpaper Engine sizes its window a frame larger than asked and draws over all of it (1280 x 720
  # gives 1296 x 759), so livewall draws at the size of the picture Wallpaper Engine made.
  $script:drawW, $script:drawH = $size.Split("x") | ForEach-Object { [int]$_ }
  $options = 'clock={0}&ptr={1},{2}' -f $clock, $ptr[0].ToString('0.####', $inv), $ptr[1].ToString('0.####', $inv)

  # 2. livewall, at the time with the smallest MAE
  $best = $null; $bestT = 0
  $tries = @(); for ($t = [Math]::Max(0.5, $Wait - 6); $t -le $Wait + 0.5; $t += 0.5) { $tries += $t }
  foreach ($pass in 1, 2) {
    foreach ($t in $tries) {
      $png = "$o\lw_try.png"
      Remove-Item $png -ErrorAction SilentlyContinue
      if (-not (Render $dir $t $options $png)) { continue }
      $m = [SceneMetrics]::Compare("$o\we_1.png", $png)
      if (-not $best -or $m.Mae -lt $best.Mae) { $best = $m; $bestT = $t; Copy-Item $png "$o\lw.png" -Force }
    }
    $tries = @(); for ($t = $bestT - 0.25; $t -le $bestT + 0.25 + 1e-9; $t += 0.05) { if ($t -gt 0 -and [Math]::Abs($t - $bestT) -gt 1e-9) { $tries += [Math]::Round($t, 2) } }
  }
  Remove-Item "$o\lw_try.png" -ErrorAction SilentlyContinue
  if (-not $best) { Write-Host '   livewall drew nothing'; $rows += [pscustomobject]@{ Scene = $name; Title = $title; Verdict = 'livewall failed' }; continue }
  $mae2 = ([SceneMetrics]::Compare("$o\we_2.png", "$o\lw.png")).Mae
  $maeOpt = $null
  if ($MoreOptions -and (Render $dir $bestT ($options + '&' + $MoreOptions) "$o\lw_opt.png")) {
    $maeOpt = [Math]::Round([Math]::Min(([SceneMetrics]::Compare("$o\we_1.png", "$o\lw_opt.png")).Mae, ([SceneMetrics]::Compare("$o\we_2.png", "$o\lw_opt.png")).Mae), 3)
  }
  $low = [Math]::Min($best.Mae, $mae2)
  $verdict = if ($low -le 2.5) { 'same' } elseif ($low -le $floor.Mae) { 'within floor' } else { 'differs' }
  # 4. Where the gap is, and whether another random seed closes it
  $worst = $null; $seeds = $null; $random = $null
  if ($verdict -ne 'same') {
    $worst = ([SceneMetrics]::DiffMap("$o\we_1.png", "$o\lw.png", "$o\diff.png", 8, 5) | Select-Object -First 3) -join ' '
    $seedMae = foreach ($sd in 1, 2) {
      if (Render $dir $bestT ($options + '&seed=' + $sd) "$o\lw_seed.png") {
        [Math]::Round([Math]::Min(([SceneMetrics]::Compare("$o\we_1.png", "$o\lw_seed.png")).Mae, ([SceneMetrics]::Compare("$o\we_2.png", "$o\lw_seed.png")).Mae), 3)
      }
    }
    Remove-Item "$o\lw_seed.png" -ErrorAction SilentlyContinue
    $seeds = $seedMae -join ' '
    $random = [bool]($seedMae | Where-Object { $_ -le [Math]::Max(2.5, $floor.Mae) })
  }
  $row = [pscustomobject]@{
    Scene = $name; Title = $title; Time = $bestT
    MAE = [Math]::Round($best.Mae, 3); MAE2 = [Math]::Round($mae2, 3); RMSE = [Math]::Round($best.Rmse, 3); PSNR = [Math]::Round($best.Psnr, 2)
    SSIM = [Math]::Round($best.Ssim, 4); Over10 = [Math]::Round($best.Over10, 4)
    FloorMAE = [Math]::Round($floor.Mae, 3); FloorSSIM = [Math]::Round($floor.Ssim, 4)
    Ratio = if ($floor.Mae -gt 0) { [Math]::Round($low / $floor.Mae, 2) } else { $null }; Verdict = $verdict
    MAEOpt = $maeOpt; Worst = $worst; Seeds = $seeds; Random = $random; Options = $options
  }
  $rows += $row
  Write-Host ('   t={0} MAE {1} RMSE {2} PSNR {3} dB SSIM {4} Over10 {5:P1} | MAE 2 {9} | floor MAE {6} SSIM {7} -> {8}{10}' -f $row.Time, $row.MAE, $row.RMSE, $row.PSNR, $row.SSIM, $row.Over10, $row.FloorMAE, $row.FloorSSIM, $verdict, $row.MAE2, $(if ($MoreOptions) { " | MAE opt $maeOpt" } else { '' }))
  if ($worst) { Write-Host ('   worst cells {0} | other seeds {1} -> {2}' -f $worst, $seeds, $(if ($random) { 'random particles' } else { 'same in every seed: look at it' })) }
  $rows | Export-Csv -NoTypeInformation -Encoding UTF8 (Join-Path $Out 'results.csv')
}

# Summary table
$md = @('| Scene | Title | t (s) | MAE | MAE 2 | RMSE | PSNR (dB) | SSIM | Over10 | Floor MAE | Floor SSIM | Lower MAE / floor | Verdict | MAE opt | Worst cells | Other seeds | Random |', '|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|')
foreach ($r in ($rows | Sort-Object MAE)) {
  $md += '| {0} | {1} | {2} | {3} | {12} | {4} | {5} | {6} | {7:P1} | {8} | {9} | {10} | {11} | {13} | {14} | {15} | {16} |' -f $r.Scene, $r.Title, $r.Time, $r.MAE, $r.RMSE, $r.PSNR, $r.SSIM, $r.Over10, $r.FloorMAE, $r.FloorSSIM, $r.Ratio, $r.Verdict, $r.MAE2, $r.MAEOpt, $r.Worst, $r.Seeds, $r.Random
}
$md | Set-Content -Encoding UTF8 (Join-Path $Out 'results.md')
$md
