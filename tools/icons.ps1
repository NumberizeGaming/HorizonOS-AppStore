# Draws each app's icon: icons/<id>.bmp (32x32, for mkhzapp) and icons/<id>.png (128x128, for the website).
param([string]$Out = (Join-Path $PSScriptRoot "..\icons"))
Add-Type -AssemblyName System.Drawing
$ErrorActionPreference = "Stop"

function C($hex, $a = 255) { $v = [Convert]::ToInt32($hex, 16); [Drawing.Color]::FromArgb($a, ($v -shr 16) -band 255, ($v -shr 8) -band 255, $v -band 255) }
function RoundRect($x, $y, $w, $h, $r) {
    $p = New-Object Drawing.Drawing2D.GraphicsPath
    $p.AddArc($x, $y, 2 * $r, 2 * $r, 180, 90); $p.AddArc($x + $w - 2 * $r, $y, 2 * $r, 2 * $r, 270, 90)
    $p.AddArc($x + $w - 2 * $r, $y + $h - 2 * $r, 2 * $r, 2 * $r, 0, 90); $p.AddArc($x, $y + $h - 2 * $r, 2 * $r, 2 * $r, 90, 90)
    $p.CloseFigure(); $p
}
function Tile($g, $c1, $c2) {     # the rounded square every icon sits on
    $p = RoundRect 1 1 30 30 7
    $b = New-Object Drawing.Drawing2D.LinearGradientBrush((New-Object Drawing.PointF(0, 0)), (New-Object Drawing.PointF(0, 32)), (C $c1), (C $c2))
    $g.FillPath($b, $p)
}
function Pen($hex, $w, $a = 255) { $p = New-Object Drawing.Pen((C $hex $a), $w); $p.StartCap = "Round"; $p.EndCap = "Round"; $p }
function Brush($hex, $a = 255) { New-Object Drawing.SolidBrush((C $hex $a)) }

$draw = @{
    store = {
        param($g)
        Tile $g "9a6cf0" "6a3fc8"
        $g.DrawArc((Pen "f4eaff" 2), 11, 5, 10, 10, 180, 180)
        $g.FillRectangle((Brush "ffffff" 235), 6, 10, 20, 17)
        $g.FillPie((Brush "ffb03c"), 11, 15, 10, 10, 180, 180)
        $g.DrawLine((Pen "ff6ea0" 1.4), 9, 20.5, 23, 20.5)
        $g.DrawLine((Pen "6ec8ff" 1.2), 11, 23, 21, 23)
    }
    fireworks = {
        param($g)
        Tile $g "232a5c" "0c0f26"
        $cols = @("ff5a6e", "ffc83c", "6edcff", "a0ff78", "e678ff", "ffffff", "ff9a50", "6eb4ff")
        for ($i = 0; $i -lt 16; $i++) {
            $a = $i * [Math]::PI / 8; $c = $cols[$i % 8]
            $g.DrawLine((Pen $c 1.6), [float](16 + 4 * [Math]::Cos($a)), [float](13 + 4 * [Math]::Sin($a)), [float](16 + 10 * [Math]::Cos($a)), [float](13 + 10 * [Math]::Sin($a)))
        }
        $g.FillEllipse((Brush "fff4c8"), 14.5, 11.5, 3, 3)
        $g.DrawLine((Pen "ffe6b4" 1.2 160), 16, 27, 16, 21)
    }
    notes = {
        param($g)
        Tile $g "ffb84d" "f08a24"
        $p = New-Object Drawing.Drawing2D.GraphicsPath
        $p.AddLines([Drawing.PointF[]]@((New-Object Drawing.PointF(7, 6)), (New-Object Drawing.PointF(25, 6)), (New-Object Drawing.PointF(25, 20)), (New-Object Drawing.PointF(19, 26)), (New-Object Drawing.PointF(7, 26))))
        $p.CloseFigure()
        $g.FillPath((Brush "ffec8c"), $p)
        $f = New-Object Drawing.Drawing2D.GraphicsPath
        $f.AddLines([Drawing.PointF[]]@((New-Object Drawing.PointF(25, 20)), (New-Object Drawing.PointF(19, 20)), (New-Object Drawing.PointF(19, 26))))
        $f.CloseFigure(); $g.FillPath((Brush "e8c850"), $f)
        foreach ($y in 11, 15, 19) { $g.DrawLine((Pen "b49a3c" 1.2), 10, $y, [float]($(if ($y -eq 19) { 16 } else { 22 })), $y) }
    }
    stopwatch = {
        param($g)
        Tile $g "3c4670" "1a1e34"
        $g.FillRectangle((Brush "dfe4ff"), 14, 3.5, 4, 3)
        $g.DrawLine((Pen "dfe4ff" 2), 23, 8, 25, 6)
        $g.FillEllipse((Brush "ffffff"), 6, 7, 20, 20)
        $g.DrawEllipse((Pen "8a94c8" 1.4), 6, 7, 20, 20)
        for ($i = 0; $i -lt 12; $i++) { $a = $i * [Math]::PI / 6; $g.DrawLine((Pen "a0a8d0" 0.9), [float](16 + 8.2 * [Math]::Cos($a)), [float](17 + 8.2 * [Math]::Sin($a)), [float](16 + 9.2 * [Math]::Cos($a)), [float](17 + 9.2 * [Math]::Sin($a))) }
        $g.DrawLine((Pen "ff5a78" 1.8), 16, 17, 21, 12)
        $g.FillEllipse((Brush "283050"), 14.6, 15.6, 2.8, 2.8)
    }
    piano = {
        param($g)
        Tile $g "7a5cd6" "3e2a86"
        $g.FillRectangle((Brush "f8f8fc"), 5, 8, 22, 17)
        for ($i = 1; $i -lt 6; $i++) { $g.DrawLine((Pen "9a96b0" 0.8), [float](5 + $i * 22 / 6), 8, [float](5 + $i * 22 / 6), 25) }
        foreach ($k in 1, 2, 4, 5) { $g.FillRectangle((Brush "201c2c"), [float](5 + $k * 22 / 6 - 1.6), 8, 3.2, 10) }
        $g.FillRectangle((Brush "ffd166"), 5, 6, 22, 2)
    }
    bloom = {
        param($g)
        Tile $g "ffd6e4" "ffeccf"
        $g.DrawLine((Pen "4caa58" 2), 16, 20, 16, 11)
        $g.FillEllipse((Brush "4caa58"), 16, 14, 5, 3)
        foreach ($a in 0, 72, 144, 216, 288) { $r = $a * [Math]::PI / 180; $g.FillEllipse((Brush "ff6eaa"), [float](16 + 4.2 * [Math]::Sin($r) - 3), [float](9 - 4.2 * [Math]::Cos($r) - 3), 6, 6) }
        $g.FillEllipse((Brush "ffd250"), 13.5, 6.5, 5, 5)
        $p = New-Object Drawing.Drawing2D.GraphicsPath
        $p.AddLines([Drawing.PointF[]]@((New-Object Drawing.PointF(9, 20)), (New-Object Drawing.PointF(23, 20)), (New-Object Drawing.PointF(21, 28)), (New-Object Drawing.PointF(11, 28))))
        $p.CloseFigure(); $g.FillPath((Brush "d6764f"), $p)
        $g.FillRectangle((Brush "e88c64"), 8, 19, 16, 3)
        $g.FillEllipse((Brush "46281e"), 13, 23, 1.6, 1.6); $g.FillEllipse((Brush "46281e"), 17.4, 23, 1.6, 1.6)
    }
    qwenrunner = {
        param($g)
        Tile $g "8a5cf0" "e8649a"
        $g.FillPath((Brush "ffffff" 240), (RoundRect 5 7 18 12 4))
        $g.FillPolygon((Brush "ffffff" 240), [Drawing.PointF[]]@((New-Object Drawing.PointF(9, 18.5)), (New-Object Drawing.PointF(14, 18.5)), (New-Object Drawing.PointF(8, 23))))
        foreach ($x in 9, 13.2, 17.4) { $g.FillEllipse((Brush "8a5cf0"), [float]$x, 11.6, 2.6, 2.6) }
        $g.FillPath((Brush "3a1f6e" 220), (RoundRect 15 17 12 9 3))
        $g.DrawLine((Pen "ffd0e8" 1.2), 18, 21.5, 24, 21.5)
    }
    hundred = {
        param($g)
        Tile $g "2a2350" "100c22"
        $cols = @("7a5ce0", "9a60d8", "c064c0", "e064a8", "f86496", "7a5ce0", "a862d0", "d864b0", "f86496")
        for ($r = 0; $r -lt 3; $r++) { for ($c = 0; $c -lt 3; $c++) {
            $x = [float](5.5 + $c * 7.4); $y = [float](6 + $r * 7)
            $g.FillRectangle((Brush $cols[$r * 3 + $c]), $x, $y, 6.4, 5.4)
            $g.FillRectangle((Brush "100c22"), [float]($x + 0.9), [float]($y + 0.9), 4.6, 3.6)
            $g.FillRectangle((Brush "e8e0ff"), [float]($x + 1.4), [float]($y + 1.5), 2.2, 0.8)
            $g.FillRectangle((Brush "e8e0ff" 150), [float]($x + 1.4), [float]($y + 2.8), 3.4, 0.7) } }
    }
    thousand = {
        param($g)
        Tile $g "1a1830" "0a0a14"
        for ($r = 0; $r -lt 5; $r++) { for ($c = 0; $c -lt 5; $c++) {
            $h = ($r * 5 + $c) * 14.4
            $col = [Drawing.Color]::FromArgb(255, [int](127 + 127 * [Math]::Cos($h * [Math]::PI / 180)), [int](127 + 127 * [Math]::Cos(($h - 120) * [Math]::PI / 180)), [int](127 + 127 * [Math]::Cos(($h + 120) * [Math]::PI / 180)))
            $x = [float](4.5 + $c * 4.8); $y = [float](5 + $r * 4.6)
            $g.FillRectangle((New-Object Drawing.SolidBrush $col), $x, $y, 4, 3.6)
            $g.FillRectangle((Brush "ffffff" 200), [float]($x + 0.8), [float]($y + 1.2), 1.8, 0.6) } }
    }
    bricks = {
        param($g)
        Tile $g "1c2148" "0c0e20"
        $cols = @("ff5e78", "ff9650", "ffd65a", "78dc82")
        for ($r = 0; $r -lt 4; $r++) { for ($c = 0; $c -lt 4; $c++) {
            if (($r -eq 3 -and $c -eq 1) -or ($r -eq 2 -and $c -eq 2)) { continue }
            $g.FillRectangle((Brush $cols[$r]), [float](5 + $c * 5.6), [float](5 + $r * 3.6), 5, 3) } }
        $g.FillEllipse((Brush "ffffff"), 17, 18.5, 4, 4)
        $g.FillRectangle((Brush "6eb4ff"), 9, 25, 14, 2.6)
    }
}

New-Item -ItemType Directory -Force $Out | Out-Null
foreach ($id in $draw.Keys) {
    foreach ($size in 32, 128) {
        $bmp = New-Object Drawing.Bitmap($size, $size, [Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $g = [Drawing.Graphics]::FromImage($bmp)
        $g.SmoothingMode = "AntiAlias"; $g.PixelOffsetMode = "HighQuality"
        $g.Clear([Drawing.Color]::Transparent)
        $g.ScaleTransform($size / 32.0, $size / 32.0)
        & $draw[$id] $g
        $g.Dispose()
        if ($size -eq 128) { $bmp.Save((Join-Path $Out "$id.png"), [Drawing.Imaging.ImageFormat]::Png) }
        else {
            # a 32-bit top-down BMP written by hand, so the see-through corners stay see-through
            $ms = New-Object IO.MemoryStream; $bw = New-Object IO.BinaryWriter($ms)
            $bw.Write([byte[]][char[]]"BM"); $bw.Write([uint32](54 + 4096)); $bw.Write([uint32]0); $bw.Write([uint32]54)
            $bw.Write([uint32]40); $bw.Write([int32]32); $bw.Write([int32]-32); $bw.Write([uint16]1); $bw.Write([uint16]32)
            $bw.Write([uint32]0); $bw.Write([uint32]4096); $bw.Write([int32]2835); $bw.Write([int32]2835); $bw.Write([uint32]0); $bw.Write([uint32]0)
            for ($y = 0; $y -lt 32; $y++) { for ($x = 0; $x -lt 32; $x++) { $p = $bmp.GetPixel($x, $y); $bw.Write([byte]$p.B); $bw.Write([byte]$p.G); $bw.Write([byte]$p.R); $bw.Write([byte]$p.A) } }
            $bw.Flush(); [IO.File]::WriteAllBytes((Join-Path $Out "$id.bmp"), $ms.ToArray())
        }
        $bmp.Dispose()
    }
}
Get-ChildItem $Out | ForEach-Object { "$($_.Name) $($_.Length)" }
