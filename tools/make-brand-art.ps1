# THE CAT AND THE NAME (v1.0.9): draws the logo pictures and src/cat_dots.hpp from tools/cat-dots.txt (x y size of every dot of the owner's cat).
# The menu draws the moving ones itself (src/brand.cpp); these pictures are for the intro, the windows and Geode's mod list.
Add-Type -AssemblyName System.Drawing
$root = Split-Path $PSScriptRoot -Parent
$inv = [Globalization.CultureInfo]::InvariantCulture
$dots = New-Object Collections.Generic.List[double[]]
foreach ($l in Get-Content "$PSScriptRoot\cat-dots.txt") {
    $p = $l.Split(' ') | ForEach-Object { [double]::Parse($_, $inv) }
    if ($p[2] -ge 16) { $dots.Add(@(($p[0] - 2.1), $p[1])); $dots.Add(@(($p[0] + 2.1), $p[1])) } else { $dots.Add(@($p[0], $p[1])) }
}
$minX = ($dots | ForEach-Object { $_[0] } | Measure-Object -Minimum).Minimum; $maxX = ($dots | ForEach-Object { $_[0] } | Measure-Object -Maximum).Maximum
$minY = ($dots | ForEach-Object { $_[1] } | Measure-Object -Minimum).Minimum; $maxY = ($dots | ForEach-Object { $_[1] } | Measure-Object -Maximum).Maximum
$w = $maxX - $minX; $h = $maxY - $minY
"$($dots.Count) dots, $w x $h"
$out = "#pragma once`n`n// made by tools/make-brand-art.ps1: the dots of the cat, x to the right, y up, in points of a CAT_W x CAT_H box`nnamespace synca::brand {`n    constexpr float CAT_W = $($w.ToString('0.0',$inv))f, CAT_H = $($h.ToString('0.0',$inv))f;`n    constexpr int CAT_DOTS = $($dots.Count);`n    constexpr float CAT[CAT_DOTS][2] = {`n"
$line = '       '
foreach ($d in $dots) { $line += " { $(($d[0]-$minX).ToString('0.0',$inv))f, $(($maxY-$d[1]).ToString('0.0',$inv))f },"; if ($line.Length -gt 130) { $out += "$line`n"; $line = '       ' } }
$out += "$line`n    };`n}`n"
[IO.File]::WriteAllText("$root\src\cat_dots.hpp", $out, (New-Object Text.UTF8Encoding($false)))

$name = -join [char[]](0x3067, 0x3044, 0x3073, 0x3063, 0x3069)
function New-Pic($pw, $ph) { $b = New-Object Drawing.Bitmap $pw, $ph, ([Drawing.Imaging.PixelFormat]::Format32bppArgb); $g = [Drawing.Graphics]::FromImage($b); $g.SmoothingMode = 'AntiAlias'; $g.PixelOffsetMode = 'HighQuality'; $b, $g }
function Get-Fill($pw, $ph) { $f = New-Object Drawing.Drawing2D.LinearGradientBrush (New-Object Drawing.PointF 0, 0), (New-Object Drawing.PointF $pw, ($ph * 0.5)), ([Drawing.Color]::FromArgb(255, 172, 92, 255)), ([Drawing.Color]::FromArgb(255, 255, 84, 196)); $f.WrapMode = 'TileFlipXY'; $f }
function Add-Cat($g, $brush, $x, $y, $size, $fat) { $k = $size / $h; foreach ($d in $dots) { $r = $fat * $k; $g.FillEllipse($brush, [single]($x + ($d[0] - $minX) * $k - $r), [single]($y + ($d[1] - $minY) * $k - $r), [single]($r * 2), [single]($r * 2)) } }
function Get-Word($size) {
    $path = New-Object Drawing.Drawing2D.GraphicsPath
    $fam = New-Object Drawing.FontFamily 'Yu Gothic'
    $path.AddString($name, $fam, 1, $size, (New-Object Drawing.PointF 0, 0), ([Drawing.StringFormat]::GenericTypographic))
    $path
}
function Add-Word($g, $brush, $x, $y, $width) {   # its box: width points wide; returns the height
    $path = Get-Word 400; $b = $path.GetBounds(); $fat = 26.0; $k = $width / ($b.Width + $fat)
    $m = New-Object Drawing.Drawing2D.Matrix; $m.Translate($x, $y); $m.Scale($k, $k); $m.Translate(-$b.X + $fat / 2, -$b.Y + $fat / 2); $path.Transform($m)
    $pen = New-Object Drawing.Pen $brush, ([single]($fat * $k)); $pen.LineJoin = 'Round'; $pen.StartCap = 'Round'; $pen.EndCap = 'Round'
    $g.FillPath($brush, $path); $g.DrawPath($pen, $path); ($b.Height + $fat) * $k
}
$path = Get-Word 400; $wb = $path.GetBounds(); $ratio = ($wb.Height + 26) / ($wb.Width + 26)
$white = [Drawing.Brushes]::White
# the word as a white mask (the moving gradient) and in its colours
$ww = 1000; $wh = [int][Math]::Ceiling($ww * $ratio) + 12
$b, $g = New-Pic ($ww + 12) $wh; [void](Add-Word $g $white 6 6 $ww); $b.Save("$root\resources\synca-word.png"); $g.Dispose()
$b, $g = New-Pic ($ww + 12) $wh; [void](Add-Word $g (Get-Fill $ww $wh) 6 6 $ww); $b.Save("$root\resources\fxart-logo.png"); $g.Dispose()
"word $($ww+12) x $wh"
# one dot, white
$b, $g = New-Pic 64 64; $g.FillEllipse($white, 2, 2, 60, 60); $b.Save("$root\resources\synca-dot-solid.png"); $g.Dispose()
# the cat alone
foreach ($t in @(@('resources\fxart-emblem.png', 1024, 1.9), @('resources\synca-logo-2k.png', 1024, 1.9), @('resources\synca-mark.png', 256, 3.1))) {
    $s = $t[1]; $b, $g = New-Pic $s $s; $size = $s * 0.92; Add-Cat $g (Get-Fill $s $s) (($s - $size * $w / $h) / 2) (($s - $size) / 2) $size $t[2]; $b.Save("$root\$($t[0])"); $g.Dispose()
}
# Geode's mod list: the cat on a dark plate
$s = 336; $b, $g = New-Pic $s $s
$plate = New-Object Drawing.Drawing2D.GraphicsPath; $c = 76
$plate.AddArc(2, 2, $c, $c, 180, 90); $plate.AddArc($s - $c - 3, 2, $c, $c, 270, 90); $plate.AddArc($s - $c - 3, $s - $c - 3, $c, $c, 0, 90); $plate.AddArc(2, $s - $c - 3, $c, $c, 90, 90); $plate.CloseFigure()
$g.FillPath((New-Object Drawing.Drawing2D.LinearGradientBrush (New-Object Drawing.PointF 0, 0), (New-Object Drawing.PointF $s, $s), ([Drawing.Color]::FromArgb(255, 34, 16, 54)), ([Drawing.Color]::FromArgb(255, 12, 7, 20))), $plate)
$g.DrawPath((New-Object Drawing.Pen (Get-Fill $s $s), 4), $plate)
Add-Cat $g (Get-Fill $s $s) (($s - 268 * $w / $h) / 2) 34 268 2.0
$b.Save("$root\logo.png"); $g.Dispose()
