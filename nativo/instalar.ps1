# Central de Cabine - instalador
# 1) acha o American Truck Simulator (e o ETS2, se tiver) nas bibliotecas da Steam
# 2) copia o plugin central_ats_plugin.dll para <jogo>\bin\win_x64\plugins
# 3) instala o app em %LOCALAPPDATA%\Programs\CentralATS e cria atalhos
# Uso: instalar.bat            (instala)
#      instalar.bat -Desinstalar
#      instalar.bat -Testar      (só mostra onde achou os jogos, não instala nada)
#      instalar.bat -Pasta "D:gamesAmerican Truck Simulator"   (jogo fora da Steam)
#      instalar.bat -Abrir       (abre a Central no fim: o CentralATS-Setup.exe usa)
param([switch]$Desinstalar, [switch]$Testar, [string]$Pasta, [switch]$Abrir)

$ErrorActionPreference = "Stop"
$aqui = Split-Path -Parent $MyInvocation.MyCommand.Path
$destinoApp = Join-Path $env:LOCALAPPDATA "Programs\CentralATS"
$jogos = @(
  @{ Nome = "American Truck Simulator"; Pasta = "American Truck Simulator"; Exe = "amtrucks.exe" },
  @{ Nome = "Euro Truck Simulator 2"; Pasta = "Euro Truck Simulator 2"; Exe = "eurotrucks2.exe" }
)
$dlls = @("central_ats_plugin.dll", "central_ats_screen.dll")
$mod = "central_ats_tela.scs"
$docs = [Environment]::GetFolderPath("MyDocuments")

function Bibliotecas-Steam {
  $steam = $null
  try { $steam = (Get-ItemProperty "HKCU:\Software\Valve\Steam" -ErrorAction Stop).SteamPath } catch {}
  if (-not $steam) { $steam = "${env:ProgramFiles(x86)}\Steam" }
  $libs = @($steam)
  $vdf = Join-Path $steam "steamapps\libraryfolders.vdf"
  if (Test-Path $vdf) {
    foreach ($m in Select-String -Path $vdf -Pattern '"path"\s+"([^"]+)"') {
      $libs += $m.Matches[0].Groups[1].Value -replace '\\\\', '\'
    }
  }
  $libs | ForEach-Object { $_ -replace '/', '\' } | Select-Object -Unique
}

function Pastas-Plugins {
  $achados = @()
  # pasta informada à mão (jogo instalado fora da Steam)
  if ($Pasta) {
    foreach ($j in $jogos) {
      $bin = Join-Path $Pasta "bin\win_x64"
      if (Test-Path (Join-Path $bin $j.Exe)) {
        $achados += [pscustomobject]@{ Jogo = $j.Nome; Plugins = (Join-Path $bin "plugins"); Mods = (Join-Path $docs "$($j.Pasta)\mod") }
      }
    }
    if ($achados.Count -eq 0) { Write-Host "  Nao achei o jogo em $Pasta\bin\win_x64" -ForegroundColor Yellow }
    return $achados
  }
  foreach ($lib in Bibliotecas-Steam) {
    foreach ($j in $jogos) {
      $bin = Join-Path $lib "steamapps\common\$($j.Pasta)\bin\win_x64"
      if (Test-Path (Join-Path $bin $j.Exe)) {
        $achados += [pscustomobject]@{ Jogo = $j.Nome; Plugins = (Join-Path $bin "plugins"); Mods = (Join-Path $docs "$($j.Pasta)\mod") }
      }
    }
  }
  $achados
}

function Atalho($caminho, $alvo) {
  $ws = New-Object -ComObject WScript.Shell
  $s = $ws.CreateShortcut($caminho)
  $s.TargetPath = $alvo
  $s.WorkingDirectory = Split-Path $alvo
  $s.Description = "Central de Cabine - Ctrl+1 mostra/esconde por cima do jogo"
  $s.Save()
}

$desktop = [Environment]::GetFolderPath("Desktop")
$menu = Join-Path ([Environment]::GetFolderPath("Programs")) "Central de Cabine.lnk"
# atalhos do nome antigo (Central ATS): a atualização troca por estes e não deixa os velhos para trás
$atalhosAntigos = @((Join-Path $desktop "Central ATS.lnk"), (Join-Path ([Environment]::GetFolderPath("Programs")) "Central ATS.lnk"))
$jogosAchados = @(Pastas-Plugins)

Write-Host ""
if ($Testar) {
  Write-Host "  Bibliotecas da Steam:"; Bibliotecas-Steam | ForEach-Object { Write-Host "    $_" }
  Write-Host "  Jogos encontrados:"; $jogosAchados | ForEach-Object { Write-Host "    $($_.Jogo) -> $($_.Plugins)" }
  if ($jogosAchados.Count -eq 0) { Write-Host "    nenhum" }
  exit 0
}
if ($Desinstalar) {
  Get-Process CentralATS -ErrorAction SilentlyContinue | Stop-Process -Force
  foreach ($j in $jogosAchados) {
    foreach ($d in $dlls) {
      $dll = Join-Path $j.Plugins $d
      if (Test-Path $dll) { Remove-Item $dll -Force; Write-Host "  $d removido do $($j.Jogo)" }
    }
    $m = Join-Path $j.Mods $mod
    if (Test-Path $m) { Remove-Item $m -Force; Write-Host "  Mod da tela removido do $($j.Jogo)" }
  }
  Remove-Item (Join-Path $desktop "Central de Cabine.lnk"), $menu -Force -ErrorAction SilentlyContinue
  Remove-Item $atalhosAntigos -Force -ErrorAction SilentlyContinue
  if (Test-Path $destinoApp) { Remove-Item $destinoApp -Recurse -Force }
  Write-Host "  Central de Cabine desinstalada."
  exit 0
}

if (-not (Test-Path (Join-Path $aqui "central_ats_plugin.dll")) -or -not (Test-Path (Join-Path $aqui "CentralATS.exe"))) {
  Write-Host "  Rode este instalador de dentro da pasta da Central de Cabine (com CentralATS.exe e central_ats_plugin.dll)." -ForegroundColor Red
  exit 1
}

if ($jogosAchados.Count -eq 0) {
  Write-Host "  Nao achei o American Truck Simulator instalado pela Steam." -ForegroundColor Yellow
  Write-Host "  Abra o jogo uma vez com a Central aberta e use Ajustes > Instalacao."
} else {
  foreach ($j in $jogosAchados) {
    New-Item -ItemType Directory -Force $j.Plugins | Out-Null
    try {
      foreach ($d in $dlls) {
        if (Test-Path (Join-Path $aqui $d)) { Copy-Item (Join-Path $aqui $d) $j.Plugins -Force }
      }
      # area da tela do GPS de cada caminhao: so na primeira vez (o jogador pode ter calibrado caminhoes de mod)
      $ini = Join-Path $aqui "central_ats_screen.ini"
      if ((Test-Path $ini) -and -not (Test-Path (Join-Path $j.Plugins "central_ats_screen.ini"))) { Copy-Item $ini $j.Plugins }
      Write-Host "  Plugins instalados no $($j.Jogo):" -ForegroundColor Green
      Write-Host "    $($j.Plugins)"
    } catch {
      Write-Host "  Nao consegui copiar para $($j.Plugins) (jogo aberto?). Depois use Ajustes > Instalacao na Central." -ForegroundColor Yellow
    }
    if (Test-Path (Join-Path $aqui $mod)) {
      New-Item -ItemType Directory -Force $j.Mods | Out-Null
      Copy-Item (Join-Path $aqui $mod) $j.Mods -Force
      Write-Host "  Mod da tela da cabine copiado para $($j.Mods)" -ForegroundColor Green
    }
  }
}

Get-Process CentralATS -ErrorAction SilentlyContinue | Stop-Process -Force
New-Item -ItemType Directory -Force $destinoApp | Out-Null
Copy-Item (Join-Path $aqui "CentralATS.exe") $destinoApp -Force
# o mapa que o jogador gerou (ui\mapa\ats.bin e locais.json) sobrevive a reinstalacao
$mapaUi = Join-Path $destinoApp "ui\mapa"
$guardado = Join-Path $env:TEMP "CentralATS-mapa-guardado"
if (Test-Path $guardado) { Remove-Item $guardado -Recurse -Force }
New-Item -ItemType Directory -Force $guardado | Out-Null
foreach ($f in "ats.bin", "locais.json") { if (Test-Path (Join-Path $mapaUi $f)) { Copy-Item (Join-Path $mapaUi $f) $guardado -Force } }
if (Test-Path (Join-Path $destinoApp "ui")) { Remove-Item (Join-Path $destinoApp "ui") -Recurse -Force }
Copy-Item (Join-Path $aqui "ui") $destinoApp -Recurse -Force
New-Item -ItemType Directory -Force $mapaUi | Out-Null
Get-ChildItem $guardado | ForEach-Object { Copy-Item $_.FullName $mapaUi -Force }
Remove-Item $guardado -Recurse -Force
# o que vai dentro dos jogos fica guardado com o app: Ajustes > Instalacao instala/atualiza depois
# (jogo atualizado, verificacao de arquivos da Steam, jogo instalado depois da Central)
if (Test-Path (Join-Path $aqui "jogo")) {
  if (Test-Path (Join-Path $destinoApp "jogo")) { Remove-Item (Join-Path $destinoApp "jogo") -Recurse -Force }
  Copy-Item (Join-Path $aqui "jogo") $destinoApp -Recurse -Force
}
# scrcpy (apps do celular na central), se veio junto
if (Test-Path (Join-Path $aqui "scrcpy")) { Copy-Item (Join-Path $aqui "scrcpy") $destinoApp -Recurse -Force }
# gerador do mapa da Central (Ajustes > Navegacao > Gerar mapa), se veio junto
if (Test-Path (Join-Path $aqui "mapa")) {
  if (Test-Path (Join-Path $destinoApp "mapa")) { Remove-Item (Join-Path $destinoApp "mapa") -Recurse -Force }
  Copy-Item (Join-Path $aqui "mapa") $destinoApp -Recurse -Force
}
$exe = Join-Path $destinoApp "CentralATS.exe"
Atalho (Join-Path $desktop "Central de Cabine.lnk") $exe
Atalho $menu $exe
Remove-Item $atalhosAntigos -Force -ErrorAction SilentlyContinue
Write-Host "  App instalado em $destinoApp" -ForegroundColor Green
Write-Host "  Atalho 'Central de Cabine' criado na area de trabalho."
Write-Host ""
Write-Host "  Pronto! Abra a Central de Cabine, depois o jogo. Na primeira vez o jogo avisa que"
Write-Host "  detectou plugins do SDK: clique em OK. Ctrl+1 mostra/esconde a central."
Write-Host "  Para a tela do GPS da cabine: no jogo, abra o Gerenciador de Mods e ative"
Write-Host "  'Central de Cabine - tela da cabine'."
Write-Host "  Depois de atualizar o jogo: Central > Ajustes > Instalacao."
Write-Host ""
if ($Abrir) { Start-Process $exe }
