# Generates the package logos, tiles and splash screen for FreeFlow Launchpad: a black tile with a
# red "flow" mark (a play arrow with a speed streak), the same mark the app draws in its header.
# Run from the repository root: powershell -NoProfile -ExecutionPolicy Bypass -File tools/make-assets.ps1
Add-Type -AssemblyName System.Drawing

$out = Join-Path $PSScriptRoot "..\apps\FreeFlowLaunchpad\Assets"
New-Item -ItemType Directory -Force -Path $out | Out-Null

function New-Path($points) {
  $p = New-Object System.Drawing.Drawing2D.GraphicsPath
  $p.AddPolygon($points)
  return $p
}

# The mark, drawn into a square of side $s at ($x, $y).
function Draw-Mark($g, [float]$x, [float]$y, [float]$s) {
  $rect = New-Object System.Drawing.RectangleF($x, $y, $s, $s)
  $radius = $s * 0.22
  $round = New-Object System.Drawing.Drawing2D.GraphicsPath
  $d = $radius * 2
  $round.AddArc($x, $y, $d, $d, 180, 90)
  $round.AddArc($x + $s - $d, $y, $d, $d, 270, 90)
  $round.AddArc($x + $s - $d, $y + $s - $d, $d, $d, 0, 90)
  $round.AddArc($x, $y + $s - $d, $d, $d, 90, 90)
  $round.CloseFigure()
  $fill = New-Object System.Drawing.Drawing2D.LinearGradientBrush($rect,
    [System.Drawing.Color]::FromArgb(255, 255, 58, 66), [System.Drawing.Color]::FromArgb(255, 150, 10, 28),
    [System.Drawing.Drawing2D.LinearGradientMode]::ForwardDiagonal)
  $g.FillPath($fill, $round)
  $u = $s / 10.0
  $white = [System.Drawing.Brushes]::White
  $arrow = New-Path @(
    (New-Object System.Drawing.PointF(($x + 4.4 * $u), ($y + 2.2 * $u))),
    (New-Object System.Drawing.PointF(($x + 4.4 * $u), ($y + 7.8 * $u))),
    (New-Object System.Drawing.PointF(($x + 8.6 * $u), ($y + 5.0 * $u))))
  $g.FillPath($white, $arrow)
  # Three speed bars: the "flow".
  $bars = @(@(3.4, 2.4, 255), @(4.5, 3.0, 200), @(5.6, 2.4, 145))
  foreach ($b in $bars) {
    $brush = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb([int]$b[2], 255, 255, 255))
    $g.FillRectangle($brush, [float]($x + (3.6 - $b[1]) * $u), [float]($y + ($b[0] - 0.0) * $u + 0.0), [float]($b[1] * $u), [float](0.62 * $u))
  }
}
function New-Logo {
  param([int]$Width, [int]$Height, [string]$Name, [switch]$Wide, [switch]$Splash)

  $bitmap = New-Object System.Drawing.Bitmap($Width, $Height)
  $g = [System.Drawing.Graphics]::FromImage($bitmap)
  $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
  $g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit
  $g.Clear([System.Drawing.Color]::FromArgb(255, 8, 8, 10))

  # Red glow from the top-left, like the app's background.
  $glow = New-Object System.Drawing.Drawing2D.GraphicsPath
  $glow.AddEllipse(-$Width * 0.5, -$Height * 1.1, $Width * 1.6, $Height * 1.6)
  $pgb = New-Object System.Drawing.Drawing2D.PathGradientBrush($glow)
  $pgb.CenterColor = [System.Drawing.Color]::FromArgb(150, 200, 20, 36)
  $pgb.SurroundColors = @([System.Drawing.Color]::FromArgb(0, 8, 8, 10))
  $g.FillPath($pgb, $glow)

  if ($Wide -or $Splash) {
    $mark = [Math]::Round($Height * 0.5)
    $font = New-Object System.Drawing.Font("Segoe UI", [float]($mark * 0.4), [System.Drawing.FontStyle]::Bold, [System.Drawing.GraphicsUnit]::Pixel)
    $small = New-Object System.Drawing.Font("Segoe UI", [float]($mark * 0.17), [System.Drawing.FontStyle]::Bold, [System.Drawing.GraphicsUnit]::Pixel)
    $textWidth = $g.MeasureString("FREEFLOW", $font).Width
    $total = $mark + $mark * 0.25 + $textWidth
    $x0 = ($Width - $total) / 2
    $y0 = ($Height - $mark) / 2
    Draw-Mark $g $x0 $y0 $mark
    $g.DrawString("FREEFLOW", $font, [System.Drawing.Brushes]::White, $x0 + $mark * 1.25, $y0 + $mark * 0.06)
    $red = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 255, 70, 78))
    $g.DrawString("L A U N C H P A D", $small, $red, $x0 + $mark * 1.27, $y0 + $mark * 0.62)
  }
  else {
    $pad = $Width * 0.14
    Draw-Mark $g $pad $pad ($Width - 2 * $pad)
  }

  $bitmap.Save((Join-Path $out $Name), [System.Drawing.Imaging.ImageFormat]::Png)
  $g.Dispose()
  $bitmap.Dispose()
}

New-Logo -Width 50 -Height 50 -Name "StoreLogo.png"
New-Logo -Width 44 -Height 44 -Name "Square44x44Logo.png"
New-Logo -Width 150 -Height 150 -Name "Square150x150Logo.png"
New-Logo -Width 310 -Height 150 -Name "Wide310x150Logo.png" -Wide
New-Logo -Width 620 -Height 300 -Name "SplashScreen.png" -Splash

Write-Output "wrote assets to $out"
