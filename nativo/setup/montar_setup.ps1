# Central de Cabine - monta o CentralATS-Setup.exe: um arquivo só, que o jogador baixa e abre.
# Usa o IExpress, que já vem no Windows: o .exe solta o pacote (a pasta dist), roda o instalar.ps1
# e abre a Central no fim (Ajustes > Instalacao cuida dos jogos depois).
# Uso: powershell -File montar_setup.ps1 [-Dist <pasta dist>] [-Saida <CentralATS-Setup.exe>] [-Versao 0.6.0]
param(
  [string]$Dist = (Join-Path $PSScriptRoot "..\..\dist"),
  [string]$Saida = (Join-Path $PSScriptRoot "..\..\release\CentralATS-Setup.exe"),
  [string]$Versao = "beta"
)
$ErrorActionPreference = "Stop"
$Dist = (Resolve-Path $Dist).Path
if (-not (Test-Path (Join-Path $Dist "CentralATS.exe")) -or -not (Test-Path (Join-Path $Dist "jogo\central_ats_plugin.dll"))) {
  throw "Rode o compilar.bat antes: falta $Dist\CentralATS.exe ou $Dist\jogo"
}
$tmp = Join-Path $env:TEMP "CentralATS-montar-setup"
if (Test-Path $tmp) { Remove-Item $tmp -Recurse -Force }
New-Item -ItemType Directory $tmp | Out-Null

# o pacote inteiro num zip (o IExpress não guarda subpastas)
Compress-Archive -Path (Join-Path $Dist "*") -DestinationPath (Join-Path $tmp "pacote.zip")

# o que o .exe roda depois de se soltar numa pasta temporária
@'
@echo off
title Instalando a Central de Cabine
set D=%TEMP%\CentralATS-instalar
if exist "%D%" rmdir /s /q "%D%"
echo  Preparando os arquivos...
powershell -NoProfile -ExecutionPolicy Bypass -Command "Expand-Archive -LiteralPath '%~dp0pacote.zip' -DestinationPath '%D%' -Force" || goto erro
powershell -NoProfile -ExecutionPolicy Bypass -File "%D%\instalar.ps1" -Abrir || goto erro
rmdir /s /q "%D%"
timeout /t 6 >nul
exit /b 0
:erro
echo.
echo  A instalacao nao terminou. Feche o jogo e a Central e abra o instalador de novo.
pause
exit /b 1
'@ | Set-Content -Encoding ascii (Join-Path $tmp "setup.cmd")

New-Item -ItemType Directory -Force (Split-Path $Saida) | Out-Null
$Saida = [IO.Path]::GetFullPath($Saida)
# opções do IExpress (formato .sed)
@"
[Version]
Class=IEXPRESS
SEDVersion=3
[Options]
PackagePurpose=InstallApp
ShowInstallProgramWindow=0
HideExtractAnimation=0
UseLongFileName=1
InsideCompressed=0
CAB_FixedSize=0
CAB_ResvCodeSigning=0
RebootMode=N
InstallPrompt=
DisplayLicense=
FinishMessage=
TargetName=$Saida
FriendlyName=Central de Cabine $Versao
AppLaunched=cmd /c setup.cmd
PostInstallCmd=<None>
AdminQuietInstCmd=
UserQuietInstCmd=
SourceFiles=SourceFiles
[Strings]
FILE0="pacote.zip"
FILE1="setup.cmd"
[SourceFiles]
SourceFiles0=$tmp\
[SourceFiles0]
%FILE0%=
%FILE1%=
"@ | Set-Content -Encoding ascii (Join-Path $tmp "setup.sed")

if (Test-Path $Saida) { Remove-Item $Saida -Force }
$p = Start-Process -FilePath "$env:SystemRoot\System32\iexpress.exe" -ArgumentList "/N", "/Q", (Join-Path $tmp "setup.sed") -Wait -PassThru
if (-not (Test-Path $Saida)) { throw "O IExpress nao gerou o instalador (codigo $($p.ExitCode))" }
Remove-Item $tmp -Recurse -Force
Write-Host "  Instalador pronto: $Saida ($([math]::Round((Get-Item $Saida).Length / 1MB, 1)) MB)"
