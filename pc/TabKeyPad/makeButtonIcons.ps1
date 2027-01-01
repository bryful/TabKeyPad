# 画像を付けていないボタンに出すアイコン(icons\*.png)を作る。配色はTabKeyPad.icoに合わせる
param([string]$Output = (Join-Path $PSScriptRoot 'icons'))
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$LIGHT = '#dfe2e8'
$SHADE = '#aeb3bd'
$DARK = '#141416'
$GRAY = '#4a4a52'
$BLUE = '#418fde'
$ORANGE = '#ff5a36'
$WHITE = '#f6f6f3'

function New-Brush([string]$color)
{
    return [System.Drawing.SolidBrush]::new([System.Drawing.ColorTranslator]::FromHtml($color))
}

function New-Pen([string]$color, [single]$width)
{
    $pen = [System.Drawing.Pen]::new([System.Drawing.ColorTranslator]::FromHtml($color), $width)
    $pen.StartCap = 'Round'
    $pen.EndCap = 'Round'
    $pen.LineJoin = 'Round'
    return $pen
}

function Fill-Round($graphics, [string]$color, [single]$x, [single]$y, [single]$w, [single]$h, [single]$radius)
{
    $path = [System.Drawing.Drawing2D.GraphicsPath]::new()
    $d = $radius * 2
    $path.AddArc($x, $y, $d, $d, 180, 90)
    $path.AddArc($x + $w - $d, $y, $d, $d, 270, 90)
    $path.AddArc($x + $w - $d, $y + $h - $d, $d, $d, 0, 90)
    $path.AddArc($x, $y + $h - $d, $d, $d, 90, 90)
    $path.CloseFigure()
    $graphics.FillPath((New-Brush $color), $path)
}

function Fill-Shape($graphics, [string]$color, [single[]]$values)
{
    $points = for ($i = 0; $i -lt $values.Count; $i += 2) { [System.Drawing.PointF]::new($values[$i], $values[$i + 1]) }
    $graphics.FillPolygon((New-Brush $color), [System.Drawing.PointF[]]$points)
}

function Save-Icon([string]$name, [scriptblock]$draw)
{
    $bitmap = [System.Drawing.Bitmap]::new(256, 256, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $graphics.SmoothingMode = 'AntiAlias'
    $graphics.PixelOffsetMode = 'HighQuality'
    & $draw $graphics
    $graphics.Dispose()
    $bitmap.Save((Join-Path $Output "$name.png"), [System.Drawing.Imaging.ImageFormat]::Png)
    $bitmap.Dispose()
}

New-Item -ItemType Directory -Force $Output | Out-Null

# 画面の消えたタブレットと電源の印
Save-Icon 'sleep' {
    param($g)
    Fill-Round $g $SHADE 8 44 240 176 26
    Fill-Round $g $LIGHT 8 36 240 176 26
    Fill-Round $g $DARK 24 52 208 144 12
    $pen = New-Pen $ORANGE 15
    $g.DrawArc($pen, 88, 86, 80, 80, -50, 280)
    $g.DrawLine($pen, 128, 74, 128, 118)
}

# 画面の消えたタブレットと三日月
Save-Icon 'screenOff' {
    param($g)
    Fill-Round $g $SHADE 8 44 240 176 26
    Fill-Round $g $LIGHT 8 36 240 176 26
    Fill-Round $g $DARK 24 52 208 144 12
    $g.FillEllipse((New-Brush $ORANGE), 80, 76, 96, 96)
    $g.FillEllipse((New-Brush $DARK), 110, 62, 88, 88)
}

# 重なったページと右向きの矢印
Save-Icon 'page' {
    param($g)
    Fill-Round $g $SHADE 72 20 164 168 22
    Fill-Round $g $DARK 14 60 176 180 24
    Fill-Round $g $BLUE 20 66 164 168 20
    $pen = New-Pen $WHITE 20
    $g.DrawLine($pen, 60, 150, 142, 150)
    $g.DrawLines($pen, [System.Drawing.PointF[]]@([System.Drawing.PointF]::new(108, 114), [System.Drawing.PointF]::new(144, 150), [System.Drawing.PointF]::new(108, 186)))
}

# キーボード
Save-Icon 'keyboard' {
    param($g)
    Fill-Round $g $SHADE 6 58 244 156 24
    Fill-Round $g $LIGHT 6 50 244 156 24
    foreach ($row in 0, 1)
    {
        foreach ($column in 0..4)
        {
            $color = if ($row -eq 1 -and $column -eq 4) { $ORANGE } else { $GRAY }
            Fill-Round $g $color (24 + $column * 43) (68 + $row * 43) 36 36 7
        }
    }
    Fill-Round $g $GRAY 24 154 36 36 7
    Fill-Round $g $BLUE 67 154 122 36 7
    Fill-Round $g $GRAY 196 154 36 36 7
}

# スクリプトの書かれた紙と実行の印
Save-Icon 'script' {
    param($g)
    Fill-Round $g $LIGHT 30 14 160 228 20
    # 右上の角を折る
    $g.CompositingMode = 'SourceCopy'
    $g.FillRectangle([System.Drawing.SolidBrush]::new([System.Drawing.Color]::Transparent), 142, 10, 52, 52)
    $g.CompositingMode = 'SourceOver'
    Fill-Shape $g $SHADE 141, 14, 190, 63, 141, 63
    $pen = New-Pen $GRAY 13
    $g.DrawLines($pen, [System.Drawing.PointF[]]@([System.Drawing.PointF]::new(58, 74), [System.Drawing.PointF]::new(82, 96), [System.Drawing.PointF]::new(58, 118)))
    $g.DrawLine($pen, 98, 120, 132, 120)
    $g.DrawLine((New-Pen $SHADE 12), 58, 156, 112, 156)
    $g.DrawLine((New-Pen $SHADE 12), 58, 190, 96, 190)
    $g.FillEllipse((New-Brush $DARK), 122, 130, 118, 118)
    $g.FillEllipse((New-Brush $ORANGE), 130, 138, 102, 102)
    Fill-Shape $g $WHITE 165, 162, 165, 216, 211, 189
}
