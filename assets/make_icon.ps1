# Draws the app's icon: the magnifying glass from drawLogo in src/app/Look.cpp, on a dark tile so that it shows on
# light and dark backgrounds. The lines are thicker than in the app, because the icon is mostly seen very small.
# icon.png is used for the large sizes; icon_small.png, without the thin inner ring, for 48 pixels and less.
Add-Type -AssemblyName System.Drawing

function Write-Icon([string]$File, [int]$Size, [float]$Ring, [float]$Handle, [float]$Dot, [bool]$InnerRing) {
    $image = New-Object Drawing.Bitmap $Size, $Size
    $g = [Drawing.Graphics]::FromImage($image)
    $g.SmoothingMode = 'AntiAlias'
    $g.PixelOffsetMode = 'HighQuality'
    $g.ScaleTransform($Size / 48, $Size / 48)                       # the logo is drawn on a grid of 48 by 48
    $mint = [Drawing.Color]::FromArgb(0x8f, 0xf0, 0xe0)             # Theme::accent
    $tile = New-Object Drawing.Drawing2D.GraphicsPath
    $r = 20
    $tile.AddArc(0.5, 0.5, $r, $r, 180, 90); $tile.AddArc(47.5 - $r, 0.5, $r, $r, 270, 90)
    $tile.AddArc(47.5 - $r, 47.5 - $r, $r, $r, 0, 90); $tile.AddArc(0.5, 47.5 - $r, $r, $r, 90, 90); $tile.CloseFigure()
    $g.FillPath((New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(0x0d, 0x33, 0x3c))), $tile)
    $g.DrawPath((New-Object Drawing.Pen ([Drawing.Color]::FromArgb(110, $mint)), 1), $tile)

    $g.TranslateTransform(1.2, 1.2)
    $g.ScaleTransform(0.93, 0.93)
    $g.DrawEllipse((New-Object Drawing.Pen $mint, $Ring), 7, 7, 26, 26)
    $pen = New-Object Drawing.Pen $mint, $Handle
    $pen.StartCap = 'Round'; $pen.EndCap = 'Round'
    $g.DrawLine($pen, 30, 30, 40, 40)
    $g.FillEllipse((New-Object Drawing.SolidBrush $mint), 20 - $Dot, 20 - $Dot, 2 * $Dot, 2 * $Dot)
    if ($InnerRing) { $g.DrawEllipse((New-Object Drawing.Pen ([Drawing.Color]::FromArgb(153, $mint)), 1.8), 12.3, 12.3, 15.4, 15.4) }
    $g.Dispose()
    $image.Save("$PSScriptRoot\$File", [Drawing.Imaging.ImageFormat]::Png)
    $image.Dispose()
}
Write-Icon 'icon.png' 512 3.6 5.2 2.8 $true
Write-Icon 'icon_small.png' 96 4.4 6.4 3.6 $false
