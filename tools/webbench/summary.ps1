param([string]$Csv = "$(Split-Path $MyInvocation.MyCommand.Path)\results.csv")
function Med($a) { $s = @($a | Sort-Object); if (!$s.Count) { return 0 }; if ($s.Count % 2) { $s[[int][math]::Floor($s.Count/2)] } else { ($s[$s.Count/2-1] + $s[$s.Count/2]) / 2 } }
$rows = Import-Csv $Csv | Where-Object { $_.setup -ne 'warmup' }
foreach ($g in ($rows | Group-Object page)) {
  $base = $g.Group | Where-Object setup -eq 'base'
  $bc = Med ($base | ForEach-Object { [double]$_.cpu }); $bg = Med ($base | ForEach-Object { [double]$_.gpu }); $bm = Med ($base | ForEach-Object { [double]$_.mem }); $bgm = Med ($base | ForEach-Object { [double]$_.gpumem })
  "`n== $($g.Name)  (median of $(@($base).Count) rounds; change vs base)"
  "{0,-11} {1,15} {2,17} {3,15} {4,15} {5,5}  {6}" -f 'setup','cpu %core','gpu ms/s','mem MB','gpu mem MB','fps','spread cpu/gpu'
  foreach ($s in ($g.Group | Group-Object setup)) {
    $c = Med ($s.Group | ForEach-Object { [double]$_.cpu }); $gp = Med ($s.Group | ForEach-Object { [double]$_.gpu }); $m = Med ($s.Group | ForEach-Object { [double]$_.mem }); $gm = Med ($s.Group | ForEach-Object { [double]$_.gpumem }); $f = Med ($s.Group | ForEach-Object { [double]$_.fps })
    $pc = { param($x,$b) if ($b) { '{0,4:+0;-0;0}%' -f (($x-$b)/$b*100) } else { '' } }
    $sc = ($s.Group | ForEach-Object { [double]$_.cpu } | Measure-Object -Min -Max); $sg = ($s.Group | ForEach-Object { [double]$_.gpu } | Measure-Object -Min -Max)
    "{0,-11} {1,8:N1} {2,6} {3,10:N1} {4,6} {5,8:N1} {6,6} {7,8:N1} {8,6} {9,5:N0}  {10}-{11} / {12}-{13}" -f $s.Name, $c, (& $pc $c $bc), $gp, (& $pc $gp $bg), $m, (& $pc $m $bm), $gm, (& $pc $gm $bgm), $f, $sc.Minimum, $sc.Maximum, $sg.Minimum, $sg.Maximum
  }
}
