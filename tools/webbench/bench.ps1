# Interleaved A/B benchmark of web page wallpapers: every round runs every
# setup once per page, so drift (heat, the user's own apps) hits all alike.
param([string]$Exe = "", [int]$Rounds=3, [int]$Warm=8, [int]$Secs=12, [string[]]$Pages=@('canvas','webgl','css'), [string]$Only='')
# The page must be the visible desktop: stop your own livewall first (livewall.exe -quit;
# start it again through its sign-in task). A setup that keeps the page off the screen
# looks cheap: --disable-direct-composition did (2026-12-06, FINDINGS.md). Check by eye.
# The browser-switch setups need a test build whose web.c keeps WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS:
# since 2026-12-06 the helper replaces it. The frame cap is the helper's own fps argument.
# Runs the -web helper alone, with its own APPDATA under %TEMP%; the user's
# engine and config are not touched. Results: %TEMP%\livewall-webbench\results.csv,
# summed up by summary.ps1 -Csv <that file>.
$B = Split-Path $MyInvocation.MyCommand.Path
if (-not $Exe) { $Exe = Join-Path $B '..\..\build\livewall.exe' }
$T = Join-Path $env:TEMP 'livewall-webbench'
New-Item -ItemType Directory -Force "$T\appdata\livewall" | Out-Null
$env:APPDATA = "$T\appdata"; $env:LOCALAPPDATA = "$T\local"
$V = [ordered]@{
  'base'       = @{ a=''; f=0; s=1 }
  'inproc-gpu' = @{ a='--in-process-gpu'; f=0; s=1 }
  'no-a11y'    = @{ a='--disable-renderer-accessibility'; f=0; s=1 }
  'low-end'    = @{ a='--enable-low-end-device-mode'; f=0; s=1 }
  'no-bgnet'   = @{ a='--disable-background-networking --disable-component-update --disable-domain-reliability'; f=0; s=1 }
  'fps30'      = @{ a=''; f=30; s=1 }
}
if ($Only) { $keep = $Only -split ','; foreach ($k in @($V.Keys)) { if ($keep -notcontains $k) { $V.Remove($k) } } }
$csv = "$T\results.csv"
function Pids($helper) { $l = @($helper); Get-CimInstance Win32_Process -Filter "Name='msedgewebview2.exe'" | Where-Object { $_.CommandLine -like "*livewall-webbench*" } | ForEach-Object { $l += $_.ProcessId }; $l }
function Gpu($pids) { $h = @{}; foreach ($x in (Get-Counter "\GPU Engine(*)\Running Time" -ErrorAction SilentlyContinue).CounterSamples) { if ($x.InstanceName -match '^pid_(\d+)_luid_(0x[0-9a-f]+_0x[0-9a-f]+)' -and $pids -contains [int]$matches[1]) { $h[$matches[2]] += $x.RawValue } }; $h }
function GpuMem($pids) { $t = 0; foreach ($x in (Get-Counter "\GPU Process Memory(*)\Dedicated Usage","\GPU Process Memory(*)\Shared Usage" -ErrorAction SilentlyContinue).CounterSamples) { if ($x.InstanceName -match '^pid_(\d+)_' -and $pids -contains [int]$matches[1]) { $t += $x.CookedValue } }; $t }
function Run($page, $name, $v, $round) {
  $env:WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS = $v.a
  Get-ChildItem "$T\local\livewall" -Recurse -Directory -Filter "Local Storage" -ErrorAction SilentlyContinue | Remove-Item -Recurse -Force
  $p = Start-Process $Exe -ArgumentList "-web 100 - 1 $($v.f) `"$B\pages\$page.html`"" -PassThru
  Start-Sleep $Warm
  $pids = Pids $p.Id
  $c0 = 0; foreach ($i in $pids) { $c0 += (Get-Process -Id $i -ErrorAction SilentlyContinue).TotalProcessorTime.TotalMilliseconds }
  $g0 = Gpu $pids; $t0 = Get-Date
  Start-Sleep $Secs
  $c1 = 0; foreach ($i in $pids) { $c1 += (Get-Process -Id $i -ErrorAction SilentlyContinue).TotalProcessorTime.TotalMilliseconds }
  $g1 = Gpu $pids; $el = ((Get-Date) - $t0).TotalSeconds
  $ws = 0; foreach ($i in $pids) { $ws += (Get-CimInstance Win32_PerfFormattedData_PerfProc_Process -Filter "IDProcess=$i" -ErrorAction SilentlyContinue).WorkingSetPrivate }
  $gm = GpuMem $pids
  $gpu = 0; $luid = ''; $best = -1; foreach ($k in $g1.Keys) { $d = $g1[$k] - $g0[$k]; $gpu += $d; if ($d -gt $best) { $best = $d; $luid = $k } }
  Stop-Process -Id $p.Id -ErrorAction SilentlyContinue
  for ($k = 0; $k -lt 30 -and (Pids 0).Count -gt 1; $k++) { Start-Sleep -Milliseconds 300 }
  Start-Sleep 1
  $t = Get-ChildItem "$T\local\livewall" -Recurse -File -ErrorAction SilentlyContinue | Where-Object { $_.FullName -like "*Local Storage*" } | ForEach-Object { [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($_.FullName)) }
  $m = [regex]::Matches(($t -join ''), 'FPS\[([0-9,]*)\]DIMS\[([^\]]*)\]END')
  $rate = 0; $dims = '?'
  if ($m.Count) { $list = $m[$m.Count-1].Groups[1].Value -split ',' | Where-Object { $_ } | ForEach-Object { [int]$_ }; $rate = ($list | Select-Object -Last $Secs | Measure-Object -Average).Average; $dims = $m[$m.Count-1].Groups[2].Value }
  $row = [pscustomobject]@{ round=$round; page=$page; setup=$name; procs=$pids.Count; cpu=[math]::Round(($c1-$c0)/($el*1000)*100,1); gpu=[math]::Round($gpu/10000/$el,1); mem=[math]::Round($ws/1MB,1); gpumem=[math]::Round($gm/1MB,1); fps=[math]::Round($rate,1); luid=$luid; dims=$dims }
  $row | Export-Csv $csv -Append -NoTypeInformation
  "{0} {1,-7} {2,-11} cpu {3,5} gpu {4,6} mem {5,6} gpumem {6,6} fps {7,5} {8}" -f $round, $page, $name, $row.cpu, $row.gpu, $row.mem, $row.gpumem, $row.fps, $dims
}
# a throwaway launch so no setup pays for a cold profile
$v0 = @{ a=''; f=0; s=1 }; Run 'canvas' 'warmup' $v0 0 | Out-Null
for ($r = 1; $r -le $Rounds; $r++) { foreach ($pg in $Pages) { foreach ($k in $V.Keys) { Run $pg $k $V[$k] $r } } }
