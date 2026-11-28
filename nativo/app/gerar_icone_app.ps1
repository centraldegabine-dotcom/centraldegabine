# Central de Cabine - desenha o ícone do app (CentralATS.exe, atalhos, bandeja e instalador) no mesmo estilo
# do ícone do mod: fundo escuro, a barrinha com as bolinhas coloridas e o cartão azul da rota.
# Gera:  app\central_ats.ico                (16 a 256 px, PNG dentro do .ico)
#        setup\assistente_pequeno.bmp       (canto de cima do instalador)
#        setup\assistente_grande.bmp        (lateral das telas de boas-vindas e de fim do instalador)
# Uso: powershell -NoProfile -ExecutionPolicy Bypass -File gerar_icone_app.ps1
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
$aqui = Split-Path -Parent $MyInvocation.MyCommand.Path
$setup = Join-Path (Split-Path $aqui) "setup"

$fundo = [Drawing.Color]::FromArgb(255, 32, 33, 36)
$barra = [Drawing.Color]::FromArgb(255, 20, 21, 24)
$cores = @(
  [Drawing.Color]::FromArgb(255, 77, 143, 245),  # azul
  [Drawing.Color]::FromArgb(255, 31, 184, 90),   # verde
  [Drawing.Color]::FromArgb(255, 245, 21, 63),   # vermelho
  [Drawing.Color]::FromArgb(255, 255, 164, 0)    # laranja
)
$azulRota = [Drawing.Color]::FromArgb(255, 11, 87, 208)

function Retangulo-Arredondado([float]$x, [float]$y, [float]$w, [float]$h, [float]$r) {
  $p = New-Object Drawing.Drawing2D.GraphicsPath
  $d = [Math]::Min($r * 2, [Math]::Min($w, $h))
  $p.AddArc($x, $y, $d, $d, 180, 90)
  $p.AddArc($x + $w - $d, $y, $d, $d, 270, 90)
  $p.AddArc($x + $w - $d, $y + $h - $d, $d, $d, 0, 90)
  $p.AddArc($x, $y + $h - $d, $d, $d, 90, 90)
  $p.CloseFigure()
  $p
}

# desenha o ícone num quadrado de lado $s a partir de ($ox, $oy)
function Desenhar([Drawing.Graphics]$g, [float]$ox, [float]$oy, [float]$s) {
  $g.SmoothingMode = [Drawing.Drawing2D.SmoothingMode]::AntiAlias
  $g.PixelOffsetMode = [Drawing.Drawing2D.PixelOffsetMode]::HighQuality
  $caixa = Retangulo-Arredondado $ox $oy $s $s ($s * 0.22)
  $g.FillPath((New-Object Drawing.SolidBrush $fundo), $caixa)
  # barrinha da esquerda com as quatro bolinhas (a "dock" da Central)
  $bw = $s * 0.27
  $g.SetClip($caixa)
  $g.FillRectangle((New-Object Drawing.SolidBrush $barra), $ox, $oy, $bw, $s)
  $g.ResetClip()
  $raio = $s * 0.075
  for ($i = 0; $i -lt 4; $i++) {
    $cy = $oy + $s * (0.2 + 0.2 * $i)
    $g.FillEllipse((New-Object Drawing.SolidBrush $cores[$i]), $ox + $bw / 2 - $raio, $cy - $raio, $raio * 2, $raio * 2)
  }
  # cartão azul da rota com a seta de virar
  $cx0 = $ox + $bw + $s * 0.09; $cw = $s - $bw - $s * 0.18
  $cy0 = $oy + $s * 0.22; $ch = $s * 0.56
  $g.FillPath((New-Object Drawing.SolidBrush $azulRota), (Retangulo-Arredondado $cx0 $cy0 $cw $ch ($s * 0.08)))
  $lap = New-Object Drawing.Pen ([Drawing.Color]::White), ([Math]::Max(1.5, $s * 0.075))
  $lap.StartCap = [Drawing.Drawing2D.LineCap]::Round
  $lap.EndCap = [Drawing.Drawing2D.LineCap]::Round
  $lap.LineJoin = [Drawing.Drawing2D.LineJoin]::Round
  # haste subindo e virando para a direita
  $hx = $cx0 + $cw * 0.36; $base = $cy0 + $ch * 0.82; $curva = $cy0 + $ch * 0.42
  $ponta = $cx0 + $cw * 0.72
  $caminho = New-Object Drawing.Drawing2D.GraphicsPath
  $caminho.AddLine($hx, $base, $hx, $curva + $ch * 0.12)
  $caminho.AddBezier($hx, $curva + $ch * 0.12, $hx, $curva - $ch * 0.02, $hx + $cw * 0.06, $curva - $ch * 0.04, $hx + $cw * 0.18, $curva - $ch * 0.04)
  $caminho.AddLine($hx + $cw * 0.18, $curva - $ch * 0.04, $ponta - $cw * 0.04, $curva - $ch * 0.04)
  $g.DrawPath($lap, $caminho)
  # ponta da seta
  $pt = New-Object 'Drawing.PointF[]' 3
  $pt[0] = New-Object Drawing.PointF ($ponta + $cw * 0.1), ($curva - $ch * 0.04)
  $pt[1] = New-Object Drawing.PointF ($ponta - $cw * 0.08), ($curva - $ch * 0.24)
  $pt[2] = New-Object Drawing.PointF ($ponta - $cw * 0.08), ($curva + $ch * 0.16)
  $g.FillPolygon((New-Object Drawing.SolidBrush ([Drawing.Color]::White)), $pt)
}

function Png([int]$s) {
  $bmp = New-Object Drawing.Bitmap $s, $s, ([Drawing.Imaging.PixelFormat]::Format32bppArgb)
  $g = [Drawing.Graphics]::FromImage($bmp)
  $g.Clear([Drawing.Color]::Transparent)
  Desenhar $g 0 0 $s
  $g.Dispose()
  $ms = New-Object IO.MemoryStream
  $bmp.Save($ms, [Drawing.Imaging.ImageFormat]::Png)
  $bmp.Dispose()
  , $ms.ToArray()
}

# .ico com as imagens em PNG (o Windows Vista em diante lê assim, em todos os tamanhos)
$tamanhos = 16, 20, 24, 32, 40, 48, 64, 128, 256
$imagens = $tamanhos | ForEach-Object { , (Png $_) }
$ico = New-Object IO.MemoryStream
$w = New-Object IO.BinaryWriter $ico
$w.Write([uint16]0); $w.Write([uint16]1); $w.Write([uint16]$tamanhos.Count)
$offset = 6 + 16 * $tamanhos.Count
for ($i = 0; $i -lt $tamanhos.Count; $i++) {
  $s = $tamanhos[$i]
  $w.Write([byte]($s % 256)); $w.Write([byte]($s % 256)); $w.Write([byte]0); $w.Write([byte]0)
  $w.Write([uint16]1); $w.Write([uint16]32)
  $w.Write([uint32]$imagens[$i].Length); $w.Write([uint32]$offset)
  $offset += $imagens[$i].Length
}
foreach ($img in $imagens) { $w.Write($img) }
$w.Flush()
[IO.File]::WriteAllBytes((Join-Path $aqui "central_ats.ico"), $ico.ToArray())

# imagens do instalador (BMP sem transparência, com o fundo da tela do instalador)
function Bmp([int]$w, [int]$h, [Drawing.Color]$cor, [scriptblock]$conteudo, [string]$saida) {
  $bmp = New-Object Drawing.Bitmap $w, $h, ([Drawing.Imaging.PixelFormat]::Format24bppRgb)
  $g = [Drawing.Graphics]::FromImage($bmp)
  $g.Clear($cor)
  & $conteudo $g
  $g.Dispose()
  $bmp.Save($saida, [Drawing.Imaging.ImageFormat]::Bmp)
  $bmp.Dispose()
}
# canto de cima (o Inno usa 55x55 em 100% e escolhe a maior que couber em telas com zoom)
foreach ($s in 55, 64, 83, 110) {
  Bmp $s $s ([Drawing.Color]::White) { param($g) Desenhar $g 0 0 $s } (Join-Path $setup "assistente_pequeno_$s.bmp")
}
# lateral (164x314 em 100%; 2x para telas com zoom): fundo escuro, ícone e o nome
foreach ($k in 1, 2) {
  $W = 164 * $k; $H = 314 * $k
  Bmp $W $H ([Drawing.Color]::FromArgb(255, 14, 15, 17)) {
    param($g)
    $s = 96 * $k
    Desenhar $g (($W - $s) / 2) (70 * $k) $s
    $g.TextRenderingHint = [Drawing.Text.TextRenderingHint]::AntiAliasGridFit
    $fmt = New-Object Drawing.StringFormat
    $fmt.Alignment = [Drawing.StringAlignment]::Center
    $f1 = New-Object Drawing.Font "Segoe UI Semibold", (15 * $k), ([Drawing.GraphicsUnit]::Pixel)
    $f2 = New-Object Drawing.Font "Segoe UI", (11 * $k), ([Drawing.GraphicsUnit]::Pixel)
    $g.DrawString("Central de Cabine", $f1, [Drawing.Brushes]::White, (New-Object Drawing.RectangleF 0, (184 * $k), $W, (24 * $k)), $fmt)
    $g.DrawString("ATS e ETS2", $f2, (New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(255, 170, 174, 180))), (New-Object Drawing.RectangleF 0, (208 * $k), $W, (20 * $k)), $fmt)
  } (Join-Path $setup "assistente_grande_$k.bmp")
}
Write-Host "  Icone e imagens do instalador gerados"
