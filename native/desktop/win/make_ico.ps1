# Build the Windows app icon (a multi-size .ico, PNG-compressed entries) from the app's 512 px icon with System.Drawing; no binary is kept in the repo.
# -Src = the source PNG (repo icons/plus-icon-512.png), -Out = the .ico to write. Sizes 16 24 32 48 64 128 256 (the 256 entry is stored as width/height 0, per the ICO format).
param([Parameter(Mandatory)][string]$Src, [Parameter(Mandatory)][string]$Out)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
if (-not (Test-Path -LiteralPath $Src) -or (Get-Item -LiteralPath $Src).Length -eq 0) { throw "make_ico: missing $Src" }
$sizes = 16, 24, 32, 48, 64, 128, 256
$img = [System.Drawing.Image]::FromFile((Resolve-Path -LiteralPath $Src).Path)
$pngs = @()
foreach ($s in $sizes) {
  $bmp = New-Object System.Drawing.Bitmap $s, $s, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
  $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
  $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
  $g.Clear([System.Drawing.Color]::Transparent)
  $g.DrawImage($img, 0, 0, $s, $s)
  $g.Dispose()
  $ms = New-Object System.IO.MemoryStream
  $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
  $pngs += , $ms.ToArray()
  $ms.Dispose(); $bmp.Dispose()
}
$img.Dispose()
$fs = [System.IO.File]::Create($Out)
$w = New-Object System.IO.BinaryWriter $fs
$w.Write([uint16]0); $w.Write([uint16]1); $w.Write([uint16]$sizes.Count)   # ICONDIR: reserved, type 1 = icon, count
$off = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
  $s = $sizes[$i]; $dim = if ($s -ge 256) { 0 } else { $s }
  $w.Write([byte]$dim); $w.Write([byte]$dim); $w.Write([byte]0); $w.Write([byte]0)   # width, height, palette colors, reserved
  $w.Write([uint16]1); $w.Write([uint16]32)                                          # planes, bits per pixel
  $w.Write([uint32]$pngs[$i].Length); $w.Write([uint32]$off)                          # data size, data offset
  $off += $pngs[$i].Length
}
foreach ($p in $pngs) { $w.Write($p) }
$w.Flush(); $w.Dispose(); $fs.Dispose()
if ((Get-Item -LiteralPath $Out).Length -lt 1000) { throw "make_ico: $Out too small" }
Write-Host "make_ico: wrote $Out ($((Get-Item -LiteralPath $Out).Length) bytes, sizes $($sizes -join ' '))"
