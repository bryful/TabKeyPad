# TabKeyPad.icoを作る。サイズごとに画素の境目へ合わせ、小さくてもぼやけないようにする
# デザイン: 横長タブレットのベゼル内に2段キーパッド（上段3キー / 下段横長青+オレンジ）
param([string]$Output = (Join-Path $PSScriptRoot 'TabKeyPad.ico'), [string]$Preview = '')
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

function New-RoundedRectPath([single]$x, [single]$y, [single]$w, [single]$h, [single]$radius)
{
    $path = New-Object System.Drawing.Drawing2D.GraphicsPath
    $r = [Math]::Min($radius, [Math]::Min($w, $h) / 2)
    if ($r -le 0.25)
    {
        $path.AddRectangle([System.Drawing.RectangleF]::new($x, $y, $w, $h))
        return $path
    }
    $d = $r * 2
    $path.AddArc($x, $y, $d, $d, 180, 90)
    $path.AddArc($x + $w - $d, $y, $d, $d, 270, 90)
    $path.AddArc($x + $w - $d, $y + $h - $d, $d, $d, 0, 90)
    $path.AddArc($x, $y + $h - $d, $d, $d, 90, 90)
    $path.CloseFigure()
    return $path
}

function Fill-RoundedRect($graphics, [single]$x, [single]$y, [single]$w, [single]$h, [single]$radius, [string]$color)
{
    $path = New-RoundedRectPath $x $y $w $h $radius
    $brush = New-Object System.Drawing.SolidBrush ([System.Drawing.ColorTranslator]::FromHtml($color))
    $graphics.FillPath($brush, $path)
    $brush.Dispose()
    $path.Dispose()
}

function Fill-GradientRoundedRect($graphics, [single]$x, [single]$y, [single]$w, [single]$h, [single]$radius, [string]$topColor, [string]$bottomColor)
{
    $path = New-RoundedRectPath $x $y $w $h $radius
    $rect = [System.Drawing.RectangleF]::new($x, $y, $w, $h)
    $brush = New-Object System.Drawing.Drawing2D.LinearGradientBrush(
        $rect,
        [System.Drawing.ColorTranslator]::FromHtml($topColor),
        [System.Drawing.ColorTranslator]::FromHtml($bottomColor),
        90
    )
    $graphics.FillPath($brush, $path)
    $brush.Dispose()
    $path.Dispose()
}

function Fill-Keycap($graphics, [single]$x, [single]$y, [single]$w, [single]$h, [single]$radius, [single]$skirt, [string]$topColor, [string]$skirtColor)
{
    Fill-RoundedRect $graphics $x $y $w $h $radius $skirtColor
    if ($skirt -gt 0 -and $h - $skirt -gt 1)
    {
        Fill-RoundedRect $graphics $x $y $w ($h - $skirt) $radius $topColor
    }
}

function Fill-PixelRect($graphics, [int]$x, [int]$y, [int]$w, [int]$h, [string]$color)
{
    $brush = New-Object System.Drawing.SolidBrush ([System.Drawing.ColorTranslator]::FromHtml($color))
    $graphics.FillRectangle($brush, $x, $y, $w, $h)
    $brush.Dispose()
}

function New-IconImage([int]$size)
{
    $bitmap = New-Object System.Drawing.Bitmap $size, $size
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $graphics.Clear([System.Drawing.Color]::Transparent)

    if ($size -eq 16)
    {
        # 極小サイズは透過背景に横長タブレットを幅いっぱいでドット配置し、トレイでの視認性を優先する
        $graphics.SmoothingMode = 'None'
        $graphics.PixelOffsetMode = 'Half'
        # ベゼル (16x11, 角1px丸め)
        Fill-PixelRect $graphics 1 2 14 11 '#D8DCE3'
        Fill-PixelRect $graphics 0 3 16 9 '#D8DCE3'
        Fill-PixelRect $graphics 1 12 14 1 '#9FA6B2'
        # 画面 (13x9)
        Fill-PixelRect $graphics 1 3 13 9 '#151619'
        # 右ベゼルのカメラ点
        Fill-PixelRect $graphics 14 7 1 1 '#444852'
        # 上段キー (3x3 × 3)
        Fill-PixelRect $graphics 2 4 3 3 '#F4F4F2'
        Fill-PixelRect $graphics 6 4 3 3 '#4A4E58'
        Fill-PixelRect $graphics 10 4 3 3 '#4A4E58'
        # 下段キー (7x3 + 3x3)
        Fill-PixelRect $graphics 2 8 7 3 '#3F8FDC'
        Fill-PixelRect $graphics 10 8 3 3 '#FF5A36'
        $graphics.Dispose()
        return $bitmap
    }

    if ($size -eq 20 -or $size -eq 24)
    {
        # 小サイズ(20/24px)もタブレット本体を大きく描き、キー境界を整数画素へ合わせる
        $graphics.SmoothingMode = 'AntiAlias'
        $graphics.PixelOffsetMode = 'Half'
        $tabY = if ($size -eq 20) { 3 } else { 4 }
        $tabH = $size - $tabY * 2
        $bezelR = if ($size -eq 20) { 2.5 } else { 3.0 }
        Fill-GradientRoundedRect $graphics 0 $tabY $size $tabH $bezelR '#E2E5EB' '#B2B8C2'
        $bl = 2
        $br = if ($size -eq 20) { 2 } else { 3 }
        $bt = 2
        $bb = 2
        $scrX = $bl; $scrY = $tabY + $bt
        $scrW = $size - $bl - $br; $scrH = $tabH - $bt - $bb
        Fill-RoundedRect $graphics $scrX $scrY $scrW $scrH 1.0 '#151619'
        if ($size -eq 24)
        {
            $cam = New-Object System.Drawing.SolidBrush ([System.Drawing.ColorTranslator]::FromHtml('#3A3D45'))
            $graphics.FillEllipse($cam, 21.8, 11.4, 1.3, 1.3)
            $cam.Dispose()
        }
        $pad = 1
        $gap = 1
        $innerW = $scrW - $pad * 2
        $innerH = $scrH - $pad * 2
        $keyW = [int][Math]::Floor(($innerW - $gap * 2) / 3)
        $remW = $innerW - ($keyW * 3 + $gap * 2)
        $kx = $scrX + $pad + [int][Math]::Floor($remW / 2)
        $keyH = [int][Math]::Floor(($innerH - $gap) / 2)
        $remH = $innerH - ($keyH * 2 + $gap)
        $ky = $scrY + $pad + [int][Math]::Floor($remH / 2)
        # キー矩形は整数画素に揃えて滲みを防ぐ
        $graphics.SmoothingMode = 'None'
        Fill-PixelRect $graphics $kx $ky $keyW $keyH '#F4F4F2'
        Fill-PixelRect $graphics ($kx + $keyW + $gap) $ky $keyW $keyH '#454952'
        Fill-PixelRect $graphics ($kx + ($keyW + $gap) * 2) $ky $keyW $keyH '#454952'
        Fill-PixelRect $graphics $kx ($ky + $keyH + $gap) ($keyW * 2 + $gap) $keyH '#3F8FDC'
        Fill-PixelRect $graphics ($kx + ($keyW + $gap) * 2) ($ky + $keyH + $gap) $keyW $keyH '#FF5A36'
        $graphics.Dispose()
        return $bitmap
    }

    # 32px以上: ダーク背景角丸プレート + 立体タブレット + 2段キーパッド
    $graphics.SmoothingMode = 'AntiAlias'
    $graphics.PixelOffsetMode = 'Half'

    # 背景プレート (#242529 にごく控えめな上下グラデーション)
    Fill-GradientRoundedRect $graphics 0 0 $size $size ($size * 0.22) '#2C2E33' '#1E1F23'

    # タブレット外枠（明るいスレートベゼル）
    $tabW = [Math]::Round($size * 0.78)
    $tabH = [Math]::Round($size * 0.56)
    $tabX = [Math]::Round(($size - $tabW) / 2)
    $tabY = [Math]::Round(($size - $tabH) / 2)
    $bezelR = [Math]::Max(2.0, $size * 0.068)
    $bezelDrop = [Math]::Max(1.0, [Math]::Round($size * 0.018))

    # ごく薄い接地影
    if ($size -ge 48)
    {
        Fill-RoundedRect $graphics $tabX ($tabY + $bezelDrop) $tabW $tabH $bezelR '#111215'
    }
    Fill-RoundedRect $graphics $tabX $tabY $tabW $tabH $bezelR '#A8AEB8'
    $bezelEdge = [Math]::Max(1.0, $size * 0.009)
    Fill-GradientRoundedRect $graphics $tabX $tabY $tabW ($tabH - $bezelEdge) $bezelR '#E4E7ED' '#CBD0D8'

    # スクリーン領域（右ベゼルを少し広めにしてカメラ点を配置）
    $bLeft = [Math]::Max(2.0, [Math]::Round($size * 0.044))
    $bRight = [Math]::Max(3.0, [Math]::Round($size * 0.072))
    $bTop = [Math]::Max(2.0, [Math]::Round($size * 0.042))
    $bBottom = [Math]::Max(2.0, [Math]::Round($size * 0.044))
    $scrX = $tabX + $bLeft
    $scrY = $tabY + $bTop
    $scrW = $tabW - $bLeft - $bRight
    $scrH = $tabH - $bTop - $bBottom
    $scrR = [Math]::Max(1.0, $size * 0.028)
    Fill-RoundedRect $graphics $scrX $scrY $scrW $scrH $scrR '#151619'

    # カメラドット（右ベゼル中央）
    $camD = [Math]::Max(1.5, [Math]::Round($size * 0.026))
    $camX = $scrX + $scrW + ($bRight - $camD) / 2
    $camY = $tabY + ($tabH - $camD) / 2
    $camBrush = New-Object System.Drawing.SolidBrush ([System.Drawing.ColorTranslator]::FromHtml('#3A3D45'))
    $graphics.FillEllipse($camBrush, $camX, $camY, $camD, $camD)
    $camBrush.Dispose()

    # キーパッド（画面内に 3列×2段）
    $padX = [Math]::Max(1.0, [Math]::Round($scrW * 0.07))
    $padY = [Math]::Max(1.0, [Math]::Round($scrH * 0.10))
    $gapX = [Math]::Max(1.0, [Math]::Round($scrW * 0.055))
    $gapY = [Math]::Max(1.0, [Math]::Round($scrH * 0.085))
    $keyW = ($scrW - $padX * 2 - $gapX * 2) / 3.0
    $keyH = ($scrH - $padY * 2 - $gapY) / 2.0
    $keyR = [Math]::Max(1.0, [Math]::Min($keyW, $keyH) * 0.18)
    $skirt = if ($size -ge 48) { [Math]::Max(1.0, [Math]::Round($keyH * 0.13)) } else { 0 }

    $x0 = $scrX + $padX
    $x1 = $x0 + $keyW + $gapX
    $x2 = $x1 + $keyW + $gapX
    $y0 = $scrY + $padY
    $y1 = $y0 + $keyH + $gapY

    # 上段: 白 / 濃灰 / 濃灰
    Fill-Keycap $graphics $x0 $y0 $keyW $keyH $keyR $skirt '#F4F4F2' '#C4C8D0'
    Fill-Keycap $graphics $x1 $y0 $keyW $keyH $keyR $skirt '#40434B' '#26282E'
    Fill-Keycap $graphics $x2 $y0 $keyW $keyH $keyR $skirt '#40434B' '#26282E'
    # 下段: 青(2列幅) / オレンジ
    Fill-Keycap $graphics $x0 $y1 ($keyW * 2 + $gapX) $keyH $keyR $skirt '#3F8FDC' '#2A69A8'
    Fill-Keycap $graphics $x2 $y1 $keyW $keyH $keyR $skirt '#FF5A36' '#C43D20'

    $graphics.Dispose()
    return $bitmap
}

$sizes = 16, 20, 24, 32, 40, 48, 64, 128, 256
$images = foreach ($size in $sizes)
{
    $bitmap = New-IconImage $size
    $stream = New-Object System.IO.MemoryStream
    $bitmap.Save($stream, [System.Drawing.Imaging.ImageFormat]::Png)
    $bitmap.Dispose()
    , $stream.ToArray()
}
$file = New-Object System.IO.MemoryStream
$writer = New-Object System.IO.BinaryWriter $file
$writer.Write([uint16]0)
$writer.Write([uint16]1)
$writer.Write([uint16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; ++$i)
{
    $writer.Write([byte]($sizes[$i] % 256)) # 256は0で表す
    $writer.Write([byte]($sizes[$i] % 256))
    $writer.Write([uint16]0)
    $writer.Write([uint16]1)
    $writer.Write([uint16]32)
    $writer.Write([uint32]$images[$i].Length)
    $writer.Write([uint32]$offset)
    $offset += $images[$i].Length
}
foreach ($image in $images)
{
    $writer.Write([byte[]]$image)
}
[System.IO.File]::WriteAllBytes($Output, $file.ToArray())

if ($Preview)
{
    $sheet = New-Object System.Drawing.Bitmap 960, 640
    $graphics = [System.Drawing.Graphics]::FromImage($sheet)
    $graphics.InterpolationMode = 'NearestNeighbor'
    $graphics.PixelOffsetMode = 'Half'
    $row = 0
    foreach ($color in '#f3f3f3', '#1c1c1c')
    {
        $brush = New-Object System.Drawing.SolidBrush ([System.Drawing.ColorTranslator]::FromHtml($color))
        $graphics.FillRectangle($brush, 0, $row * 320, 960, 320)
        $brush.Dispose()
        $x = 20
        foreach ($item in @(256, 1), @(16, 8), @(24, 5), @(48, 1), @(32, 1), @(24, 1), @(20, 1), @(16, 1))
        {
            $bitmap = New-IconImage $item[0]
            $width = $item[0] * $item[1]
            $graphics.DrawImage($bitmap, $x, $row * 320 + 32, $width, $width)
            $bitmap.Dispose()
            $x += $width + 20
        }
        ++$row
    }
    $sheet.Save($Preview)
    $graphics.Dispose()
    $sheet.Dispose()
}
