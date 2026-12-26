# powershell tools\readme\change.ps1: draws docs\images\change.jpg, one wallpaper fading into the next, from two of its pictures.
param([string]$From = 'aurora', [string]$To = 'dunes', [int]$Steps = 5)
Add-Type -AssemblyName System.Drawing
$dir = Join-Path $PSScriptRoot '..\..\docs\images' | Resolve-Path
$a = [Drawing.Image]::FromFile("$dir\$From.jpg"); $b = [Drawing.Image]::FromFile("$dir\$To.jpg")
$w = 300; $h = [int]($w * $a.Height / $a.Width); $gap = 6
$strip = New-Object Drawing.Bitmap ($Steps * $w + ($Steps - 1) * $gap), $h
$g = [Drawing.Graphics]::FromImage($strip)
$g.Clear([Drawing.Color]::White); $g.InterpolationMode = 'HighQualityBicubic'
for ($i = 0; $i -lt $Steps; $i++) {
    $r = New-Object Drawing.Rectangle ($i * ($w + $gap)), 0, $w, $h
    $g.DrawImage($a, $r)
    $m = New-Object Drawing.Imaging.ColorMatrix; $t = $i / ($Steps - 1); $m.Matrix33 = $t * $t * (3 - 2 * $t)   # as fade.hlsl does
    $o = New-Object Drawing.Imaging.ImageAttributes; $o.SetColorMatrix($m)
    $g.DrawImage($b, $r, 0, 0, $b.Width, $b.Height, 'Pixel', $o)
}
$q = New-Object Drawing.Imaging.EncoderParameters 1
$q.Param[0] = New-Object Drawing.Imaging.EncoderParameter ([Drawing.Imaging.Encoder]::Quality), 88L
$strip.Save("$dir\change.jpg", ([Drawing.Imaging.ImageCodecInfo]::GetImageEncoders() | Where-Object MimeType -eq 'image/jpeg'), $q)
