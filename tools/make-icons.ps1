# Draws the SoundDeck app icon (a three-fader mixer on a violet tile) at every
# size the package, the Start menu, the taskbar and the .exe need.
# Output: native/winui-shell/Assets/*.png and Assets/SoundDeck.ico
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$assets = Join-Path $PSScriptRoot '..\native\winui-shell\Assets'

function New-Tile([int]$size, [double]$pad = 0) {
  $bmp = New-Object Drawing.Bitmap $size, $size, ([Drawing.Imaging.PixelFormat]::Format32bppArgb)
  $g = [Drawing.Graphics]::FromImage($bmp)
  $g.SmoothingMode = 'AntiAlias'; $g.PixelOffsetMode = 'HighQuality'; $g.Clear([Drawing.Color]::Transparent)
  $inset = $size * $pad
  $s = $size - 2 * $inset
  $x0 = $inset; $y0 = $inset
  # Rounded tile with a diagonal violet-to-blue gradient.
  $r = $s * 0.24
  $path = New-Object Drawing.Drawing2D.GraphicsPath
  $path.AddArc($x0, $y0, 2*$r, 2*$r, 180, 90)
  $path.AddArc($x0 + $s - 2*$r, $y0, 2*$r, 2*$r, 270, 90)
  $path.AddArc($x0 + $s - 2*$r, $y0 + $s - 2*$r, 2*$r, 2*$r, 0, 90)
  $path.AddArc($x0, $y0 + $s - 2*$r, 2*$r, 2*$r, 90, 90)
  $path.CloseFigure()
  $rect = New-Object Drawing.RectangleF $x0, $y0, $s, $s
  $grad = New-Object Drawing.Drawing2D.LinearGradientBrush $rect, ([Drawing.Color]::FromArgb(255,139,92,246)), ([Drawing.Color]::FromArgb(255,37,99,235)), 45.0
  $g.FillPath($grad, $path)
  # Soft highlight on the upper half.
  $hl = New-Object Drawing.Drawing2D.LinearGradientBrush $rect, ([Drawing.Color]::FromArgb(60,255,255,255)), ([Drawing.Color]::FromArgb(0,255,255,255)), 90.0
  $g.FillPath($hl, $path)

  # Three faders: track + knob. Small sizes get thicker strokes.
  $small = $size -le 24
  $trackW = [Math]::Max(1.6, $s * ($(if ($small) { 0.075 } else { 0.06 })))
  $knobR  = $s * ($(if ($small) { 0.115 } else { 0.095 }))
  $top = $y0 + $s * 0.22; $bottom = $y0 + $s * 0.78
  $levels = 0.35, 0.70, 0.50   # knob position from the top (0..1)
  $xs = 0.28, 0.50, 0.72
  $track = New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(110,255,255,255))
  $fill  = New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(255,255,255,255))
  for ($i = 0; $i -lt 3; $i++) {
    $cx = $x0 + $s * $xs[$i]
    $ky = $top + ($bottom - $top) * $levels[$i]
    $g.FillRectangle($track, [single]($cx - $trackW/2), [single]$top, [single]$trackW, [single]($bottom - $top))
    $g.FillRectangle($fill, [single]($cx - $trackW/2), [single]$ky, [single]$trackW, [single]($bottom - $ky))
    $g.FillEllipse($fill, [single]($cx - $knobR), [single]($ky - $knobR), [single](2*$knobR), [single](2*$knobR))
  }
  $g.Dispose()
  return $bmp
}

function Save-Png($bmp, $name) { $bmp.Save((Join-Path $assets $name), [Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose() }

# Old single-file logos are replaced by scale/targetsize variants (resolved by resources.pri).
Get-ChildItem $assets -Filter '*.png' | Remove-Item
foreach ($scale in 100, 125, 150, 200, 400) {
  $f = $scale / 100
  Save-Png (New-Tile ([int](44 * $f)) 0.04) "Square44x44Logo.scale-$scale.png"
  Save-Png (New-Tile ([int](150 * $f)) 0.22) "Square150x150Logo.scale-$scale.png"
  Save-Png (New-Tile ([int](50 * $f)) 0.0) "StoreLogo.scale-$scale.png"
}
foreach ($t in 16, 20, 24, 30, 32, 36, 40, 48, 60, 64, 72, 80, 96, 256) {
  Save-Png (New-Tile $t 0.0) "Square44x44Logo.targetsize-$t.png"
  Save-Png (New-Tile $t 0.0) "Square44x44Logo.targetsize-$($t)_altform-unplated.png"
  Save-Png (New-Tile $t 0.0) "Square44x44Logo.targetsize-$($t)_altform-lightunplated.png"
}

# Multi-size .ico with PNG entries (Vista+), used by the .exe resource.
$sizes = 16, 20, 24, 32, 40, 48, 64, 256
$images = foreach ($sz in $sizes) { $b = New-Tile $sz 0.0; $ms = New-Object IO.MemoryStream; $b.Save($ms, [Drawing.Imaging.ImageFormat]::Png); $b.Dispose(); ,$ms.ToArray() }
$out = New-Object IO.MemoryStream
$w = New-Object IO.BinaryWriter $out
$w.Write([uint16]0); $w.Write([uint16]1); $w.Write([uint16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
  $sz = $sizes[$i]; $d = $images[$i]
  $w.Write([byte]($sz % 256)); $w.Write([byte]($sz % 256)); $w.Write([byte]0); $w.Write([byte]0)
  $w.Write([uint16]1); $w.Write([uint16]32); $w.Write([uint32]$d.Length); $w.Write([uint32]$offset)
  $offset += $d.Length
}
foreach ($d in $images) { $w.Write($d) }
$w.Flush()
[IO.File]::WriteAllBytes((Join-Path $assets 'SoundDeck.ico'), $out.ToArray())
"Icons written to $((Resolve-Path $assets).Path)"
