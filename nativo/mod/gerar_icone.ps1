# Central de Cabine - gera o ícone do mod (o Gerenciador de Mods exige .jpg de 276x162)
param([string]$Out = (Join-Path $PSScriptRoot "icone.jpg"))
Add-Type -AssemblyName System.Drawing
$bmp = New-Object System.Drawing.Bitmap 276, 162
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.SmoothingMode = "AntiAlias"
$g.TextRenderingHint = "AntiAlias"
$g.Clear([System.Drawing.Color]::FromArgb(20, 22, 26))
# "tela" estilo Android Auto: barra lateral com apps redondos
$g.FillRectangle((New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::Black)), 0, 0, 46, 162)
$cores = @(@(66, 133, 244), @(29, 185, 84), @(255, 0, 51), @(249, 171, 0))
for ($i = 0; $i -lt 4; $i++) {
  $c = $cores[$i]
  $g.FillEllipse((New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb($c[0], $c[1], $c[2]))), 9, (14 + $i * 36), 28, 28)
}
# cartão azul de navegação
$g.FillRectangle((New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(11, 87, 208))), 58, 16, 120, 40)
$f1 = New-Object System.Drawing.Font("Segoe UI", 15, [System.Drawing.FontStyle]::Bold)
$f2 = New-Object System.Drawing.Font("Segoe UI", 10)
$branco = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::White)
$cinza = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(170, 176, 186))
$g.DrawString("120 mi", $f1, $branco, 66, 22)
$g.DrawString("Central de Cabine", (New-Object System.Drawing.Font("Segoe UI", 18, [System.Drawing.FontStyle]::Bold)), $branco, 56, 88)
$g.DrawString("Tela do GPS da cabine", $f2, $cinza, 59, 122)
$enc = [System.Drawing.Imaging.ImageCodecInfo]::GetImageEncoders() | Where-Object MimeType -eq "image/jpeg"
$p = New-Object System.Drawing.Imaging.EncoderParameters 1
$p.Param[0] = New-Object System.Drawing.Imaging.EncoderParameter ([System.Drawing.Imaging.Encoder]::Quality), 92L
$bmp.Save($Out, $enc, $p)
"icone: $Out"
