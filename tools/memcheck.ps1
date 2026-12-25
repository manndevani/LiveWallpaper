# memcheck.ps1 - holds livewall's own wallpapers to a memory limit.
#
#   .\tools\memcheck.ps1                         every built-in wallpaper and every one in examples\
#   .\tools\memcheck.ps1 -Only ridgeline,dunes   only these
#   .\tools\memcheck.ps1 -Also C:\x\a.hlsl       another shader or web page folder too
#
# Ends with an error when a wallpaper is over its limit, so it can stop a change.
# Memory is what the programs keep in RAM for themselves (private working set),
# with the browser's processes added for a web page, once it has settled.
# It uses a test copy with its own settings: livewall itself keeps running.
param([string[]]$Only = @(), [string[]]$Also = @(), [string]$Exe = '',
      [double]$ShaderLimit = 3, [double]$PageLimit = 60)   # MB
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$tmp = Join-Path $env:TEMP 'livewall-memcheck'
New-Item -ItemType Directory -Force $tmp | Out-Null

if (-not $Exe) {   # a test build: it leaves the real engine, sign-in task and lock screen alone
    $src = Join-Path $tmp 'src-copy'
    foreach ($d in 'src', 'tools', 'third_party') { robocopy "$root\$d" "$src\$d" /MIR /NFL /NDL /NJH /NJS /NP | Out-Null }
    Copy-Item "$root\build.bat" $src -Force
    $old = $env:CL; $env:CL = '/DLW_TEST_SCREENS'
    try { $said = & cmd.exe /c "`"$src\build.bat`"" } finally { $env:CL = $old }
    $Exe = Join-Path $src 'build\livewall.exe'
    if (-not ($said -match '^Built')) { $said; throw 'the test copy did not build' }
}

$ids = [regex]::Matches((Get-Content "$root\src\config.c" -Raw), 'L"(builtin:\w+)"') | ForEach-Object { $_.Groups[1].Value } | Select-Object -Unique
$all = @($ids | ForEach-Object { [pscustomobject]@{ Name = $_ -replace 'builtin:'; Path = $_; Page = $false } })
$files = @(Get-ChildItem "$root\examples" | Where-Object { $_.PSIsContainer -or $_.Extension -eq '.hlsl' } | ForEach-Object FullName) + $Also
$all += @($files | ForEach-Object {
    $page = Test-Path $_ -PathType Container
    [pscustomobject]@{ Name = [IO.Path]::GetFileNameWithoutExtension($_); Path = $(if ($page) { Join-Path $_ 'index.html' } else { $_ }); Page = $page } })
if ($Only) { $all = @($all | Where-Object { $Only -contains $_.Name }) }
if (-not $all) { throw 'no such wallpaper' }

# Starts the test copy with its own settings folders; $what is a wallpaper for the engine, or arguments.
function Start-Copy($name, $current, $arguments) {
    $dir = Join-Path $tmp "run-$name"
    New-Item -ItemType Directory -Force "$dir\a\livewall", "$dir\l" | Out-Null
    "[wallpaper]`r`ncurrent=$current`r`n[engine]`r`nstart_with_windows=0`r`npause_when_covered=0`r`npause_on_battery=0`r`n[lockscreen]`r`nshortcut=0`r`n[update]`r`ncheck=0`r`n" |
        Out-File -Encoding unicode "$dir\a\livewall\config.ini"
    $a = $env:APPDATA; $l = $env:LOCALAPPDATA
    $env:APPDATA = "$dir\a"; $env:LOCALAPPDATA = "$dir\l"
    try {
        if ($arguments) { Start-Process $Exe -ArgumentList $arguments -PassThru } else { Start-Process $Exe -PassThru }
    } finally { $env:APPDATA = $a; $env:LOCALAPPDATA = $l }
}
function Get-Ids($p, $name) {
    @($p.Id) + @(Get-CimInstance Win32_Process -Filter "Name='msedgewebview2.exe'" |
        Where-Object { $_.CommandLine -like "*livewall-memcheck\run-$name\l*" } | ForEach-Object ProcessId)
}
function Get-Memory($list) {
    $sum = (Get-CimInstance Win32_PerfRawData_PerfProc_Process | Where-Object { $list -contains $_.IDProcess } |
        Measure-Object WorkingSetPrivate -Sum).Sum
    $sum / 1MB
}
function Get-Median($v) { $s = @($v | Sort-Object); $s[[int][math]::Floor($s.Count / 2)] }

$pages = @($all | Where-Object Page); $shaders = @($all | Where-Object { -not $_.Page })
$run = @{}; $seen = @{}; $clock = [Diagnostics.Stopwatch]::StartNew(); $result = @()
try {
    foreach ($w in $pages) { $run[$w.Name] = Start-Copy $w.Name '' "-web 100 0,0,1920,1080 0 30 `"$($w.Path)`""; $seen[$w.Name] = @() }
    foreach ($w in $shaders) {   # one after another: one engine at a time, and it trims itself after 5 s
        $p = $run[$w.Name] = Start-Copy $w.Name $w.Path $null
        Start-Sleep 7
        if ($p.HasExited) { throw "$($w.Name) stopped" }
        $result += [pscustomobject]@{ Wallpaper = $w.Name; MB = [math]::Round((Get-Memory @($p.Id)), 1); Limit = $ShaderLimit }
        Stop-Process -Id $p.Id; $p.WaitForExit(); $run.Remove($w.Name)
    }
    if ($pages) {   # the browser gives memory back within the first minute; then the middle of five readings
        $wait = 65 - $clock.Elapsed.TotalSeconds
        if ($wait -gt 0) { Start-Sleep $wait }
        foreach ($i in 1..5) {
            foreach ($w in $pages) {
                if ($run[$w.Name].HasExited) { throw "$($w.Name) stopped" }
                $seen[$w.Name] += Get-Memory (Get-Ids $run[$w.Name] $w.Name)
            }
            if ($i -lt 5) { Start-Sleep 4 }
        }
        foreach ($w in $pages) { $result += [pscustomobject]@{ Wallpaper = $w.Name; MB = [math]::Round((Get-Median $seen[$w.Name]), 1); Limit = $PageLimit } }
    }
} finally {
    foreach ($n in @($run.Keys)) {
        $list = Get-Ids $run[$n] $n
        foreach ($id in $list) { Stop-Process -Id $id -Force -ErrorAction SilentlyContinue }
    }
}
$result | Select-Object Wallpaper, MB, Limit, @{ n = 'Result'; e = { if ($_.MB -le $_.Limit) { 'ok' } else { 'OVER THE LIMIT' } } } | Format-Table -AutoSize
if ($pages) { 'readings: ' + (($pages | ForEach-Object { "$($_.Name) " + (($seen[$_.Name] | ForEach-Object { '{0:N0}' -f $_ }) -join ' ') }) -join '; ') }
if ($result | Where-Object { $_.MB -gt $_.Limit }) { exit 1 }
