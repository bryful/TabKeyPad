# 画像を付けていないボタンに出すアイコン(icons\*.png)を作る。配色はTabKeyPad.icoに合わせる
# 配布物に添える、ユーザーが選んで使う画像(SampleIcons\*.png)も作る
param([string]$Output = (Join-Path $PSScriptRoot 'icons'), [string]$SampleOutput = (Join-Path $PSScriptRoot '..\..\SampleIcons'))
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

function Save-Icon([string]$name, [scriptblock]$draw, [string]$folder = $Output)
{
    $bitmap = [System.Drawing.Bitmap]::new(256, 256, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $graphics.SmoothingMode = 'AntiAlias'
    $graphics.PixelOffsetMode = 'HighQuality'
    & $draw $graphics
    $graphics.Dispose()
    $bitmap.Save((Join-Path $folder "$name.png"), [System.Drawing.Imaging.ImageFormat]::Png)
    $bitmap.Dispose()
}

New-Item -ItemType Directory -Force $Output, $SampleOutput | Out-Null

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

# マウス。クリックするボタンだけ色を変える
function Draw-Mouse($graphics, [string]$button)
{
    Fill-Round $graphics $SHADE 48 16 160 232 79
    Fill-Round $graphics $LIGHT 48 8 160 232 79
    if ($button -ne 'middle')
    {
        $path = [System.Drawing.Drawing2D.GraphicsPath]::new()
        if ($button -eq 'left')
        {
            $path.AddArc(48, 8, 158, 158, 180, 90)
            $path.AddLine(128, 8, 128, 112)
            $path.AddLine(128, 112, 48, 112)
        }
        else
        {
            $path.AddArc(50, 8, 158, 158, 270, 90)
            $path.AddLine(208, 112, 128, 112)
            $path.AddLine(128, 112, 128, 8)
        }
        $path.CloseFigure()
        $graphics.FillPath((New-Brush $ORANGE), $path)
    }
    $graphics.FillRectangle((New-Brush $DARK), 48, 107, 160, 10)
    $graphics.FillRectangle((New-Brush $DARK), 123, 8, 10, 104)
    Fill-Round $graphics $DARK 106 32 44 64 21
    Fill-Round $graphics $(if ($button -eq 'middle') { $ORANGE } else { $SHADE }) 115 41 26 46 12
}

Save-Icon 'leftClick' { param($g) Draw-Mouse $g 'left' }
Save-Icon 'rightClick' { param($g) Draw-Mouse $g 'right' }
Save-Icon 'middleClick' { param($g) Draw-Mouse $g 'middle' }

# ここからはユーザーが選ぶ画像。大きく見えすぎないよう、まわりに余白を残す

# 重なった2枚の紙
Save-Icon 'Copy' -folder $SampleOutput {
    param($g)
    Fill-Round $g $SHADE 98 36 112 140 16
    Fill-Round $g $DARK 38 72 128 156 22
    Fill-Round $g $LIGHT 46 80 112 140 16
    $pen = New-Pen $BLUE 14
    foreach ($y in 116, 150, 184)
    {
        $g.DrawLine($pen, 72, $y, $(if ($y -eq 184) { 108 } else { 132 }), $y)
    }
}

# はさみ
Save-Icon 'Cut' -folder $SampleOutput {
    param($g)
    $g.DrawLine((New-Pen $SHADE 22), 154, 160, 84, 46)
    $g.DrawLine((New-Pen $DARK 34), 124, 124, 133, 109)
    $g.DrawLine((New-Pen $LIGHT 22), 102, 160, 172, 46)
    $pen = New-Pen $ORANGE 18
    $g.DrawEllipse($pen, 54, 152, 56, 56)
    $g.DrawEllipse($pen, 146, 152, 56, 56)
    $g.FillEllipse((New-Brush $DARK), 120, 109, 16, 16)
}

# クリップボードと下向きの矢印
Save-Icon 'Paste' -folder $SampleOutput {
    param($g)
    Fill-Round $g $BLUE 48 46 160 176 22
    Fill-Round $g $LIGHT 66 68 124 136 10
    Fill-Round $g $DARK 84 28 88 54 18
    Fill-Round $g $SHADE 92 36 72 38 12
    $pen = New-Pen $ORANGE 20
    $g.DrawLine($pen, 128, 104, 128, 178)
    $g.DrawLines($pen, [System.Drawing.PointF[]]@([System.Drawing.PointF]::new(98, 150), [System.Drawing.PointF]::new(128, 180), [System.Drawing.PointF]::new(158, 150)))
}

# 点線の枠と、選択された行
Save-Icon 'SelectAll' -folder $SampleOutput {
    param($g)
    $pen = [System.Drawing.Pen]::new([System.Drawing.ColorTranslator]::FromHtml($LIGHT), 14)
    # 1辺が線の太さの12倍なので、四隅がどれも線の途中になる
    $pen.DashPattern = [single[]](2, 1)
    $pen.DashOffset = 1
    $g.DrawRectangle($pen, 44, 44, 168, 168)
    # 点線では角がつながらないことがあるため、四隅を埋める
    foreach ($x in 37, 205)
    {
        foreach ($y in 37, 205)
        {
            $g.FillRectangle((New-Brush $LIGHT), $x, $y, 14, 14)
        }
    }
    foreach ($y in 74, 115, 156)
    {
        Fill-Round $g $BLUE 72 $y $(if ($y -eq 156) { 72 } else { 112 }) 26 8
    }
}

# 折り返す矢印。Redoは左右を逆にする
function Draw-Turn($graphics, [string]$color)
{
    $path = [System.Drawing.Drawing2D.GraphicsPath]::new()
    $path.AddLine(58, 96, 152, 96)
    $path.AddArc(104, 96, 96, 96, 270, 180)
    $path.AddLine(152, 192, 94, 192)
    $pen = New-Pen $color 26
    $graphics.DrawPath($pen, $path)
    $graphics.DrawLines($pen, [System.Drawing.PointF[]]@([System.Drawing.PointF]::new(102, 52), [System.Drawing.PointF]::new(58, 96), [System.Drawing.PointF]::new(102, 140)))
}

Save-Icon 'Undo' -folder $SampleOutput { param($g) Draw-Turn $g $ORANGE }
Save-Icon 'Redo' -folder $SampleOutput {
    param($g)
    $g.TranslateTransform(256, 0)
    $g.ScaleTransform(-1, 1)
    Draw-Turn $g $BLUE
}
