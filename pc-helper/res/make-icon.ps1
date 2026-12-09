# Builds helper.ico (the "Redux" icon from mockup helper-window-r3/r4) with GDI+. Sizes 64 and up carry the word.
param([string]$Out = "$PSScriptRoot\helper.ico")
Add-Type -AssemblyName System.Drawing
function RoundRect($x, $y, $w, $h, $r) {
  $p = New-Object System.Drawing.Drawing2D.GraphicsPath
  $d = 2 * $r
  $p.AddArc($x, $y, $d, $d, 180, 90); $p.AddArc($x + $w - $d, $y, $d, $d, 270, 90)
  $p.AddArc($x + $w - $d, $y + $h - $d, $d, $d, 0, 90); $p.AddArc($x, $y + $h - $d, $d, $d, 90, 90)
  $p.CloseFigure(); return $p
}
function C($hex) { return [System.Drawing.ColorTranslator]::FromHtml($hex) }
$sizes = 16, 20, 24, 32, 40, 48, 64, 128, 256
$pngs = @()
foreach ($s in $sizes) {
  $label = $s -ge 64
  $bmp = New-Object System.Drawing.Bitmap $s, $s, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.SmoothingMode = 'AntiAlias'; $g.TextRenderingHint = 'AntiAliasGridFit'; $g.PixelOffsetMode = 'HighQuality'
  $k = $s / 64.0
  $g.ScaleTransform($k, $k)
  $outer = RoundRect 2 2 60 60 14
  $g.FillPath((New-Object System.Drawing.SolidBrush (C '#0d1117')), $outer)
  $g.DrawPath((New-Object System.Drawing.Pen (C '#30363d'), 1.5), $outer)
  $ih = if ($label) { 31 } else { 48 }
  $g.FillPath((New-Object System.Drawing.SolidBrush (C '#161b22')), (RoundRect 8 8 48 $ih 6))
  $w = if ($label) { 3.2 } else { 4.5 }
  if ($label) {
    $a = @(@(13,22),@(22,17),@(30,20),@(39,13),@(50,15)); $b = @(@(13,34),@(22,30),@(30,32),@(39,27),@(50,29)); $r = 2.8
  } else {
    $a = @(@(14,26),@(23,18),@(31,22),@(40,13),@(50,16)); $b = @(@(14,46),@(23,40),@(31,43),@(40,35),@(50,38)); $r = 3.6
  }
  foreach ($pair in @(@($a, '#e27dfd'), @($b, '#58a6ff'))) {
    $pen = New-Object System.Drawing.Pen (C $pair[1]), $w
    $pen.StartCap = 'Round'; $pen.EndCap = 'Round'; $pen.LineJoin = 'Round'
    $pts = $pair[0] | ForEach-Object { New-Object System.Drawing.PointF $_[0], $_[1] }
    $g.DrawLines($pen, [System.Drawing.PointF[]]$pts)
    $last = $pair[0][-1]
    $g.FillEllipse((New-Object System.Drawing.SolidBrush (C $pair[1])), $last[0] - $r, $last[1] - $r, 2 * $r, 2 * $r)
  }
  if ($label) {
    $font = New-Object System.Drawing.Font 'Segoe UI', 12.5, ([System.Drawing.FontStyle]::Bold), ([System.Drawing.GraphicsUnit]::Pixel)
    $sf = New-Object System.Drawing.StringFormat; $sf.Alignment = 'Center'
    $g.DrawString('Redux', $font, (New-Object System.Drawing.SolidBrush (C '#e6edf3')), 32, 41, $sf)
  }
  $g.Dispose()
  $ms = New-Object System.IO.MemoryStream
  $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
  $pngs += ,@($s, $ms.ToArray())
  if ($s -eq 256) { $bmp.Save("$PSScriptRoot\helper-256.png") }
  $bmp.Dispose()
}
$f = New-Object System.IO.MemoryStream
$bw = New-Object System.IO.BinaryWriter $f
$bw.Write([uint16]0); $bw.Write([uint16]1); $bw.Write([uint16]$pngs.Count)
$offset = 6 + 16 * $pngs.Count
foreach ($p in $pngs) {
  $dim = if ($p[0] -ge 256) { 0 } else { $p[0] }
  $bw.Write([byte]$dim); $bw.Write([byte]$dim); $bw.Write([byte]0); $bw.Write([byte]0)
  $bw.Write([uint16]1); $bw.Write([uint16]32); $bw.Write([uint32]$p[1].Length); $bw.Write([uint32]$offset)
  $offset += $p[1].Length
}
foreach ($p in $pngs) { $bw.Write([byte[]]$p[1]) }
[System.IO.File]::WriteAllBytes($Out, $f.ToArray())
"wrote $Out"
