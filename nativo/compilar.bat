@echo off
rem Central de Cabine - compila o plugin e o app e monta a pasta ..\dist pronta para instalar.
rem Precisa: Visual Studio Build Tools (C++) e CMake.
title Compilar Central de Cabine
setlocal
set SRC=%~dp0
rem a pasta de build fica no TEMP para fugir do limite de 260 caracteres do Windows
set BUILD=%TEMP%\cats-build
set DIST=%~dp0..\dist

cmake -S "%SRC%." -B "%BUILD%" -G "Visual Studio 18 2026" -A x64 || goto erro
cmake --build "%BUILD%" --config Release || goto erro
rem mod da tela da cabine (precisa do Node.js)
node "%SRC%mod\gerar_mod.js" "%BUILD%\mod" || goto erro

if exist "%DIST%" rmdir /s /q "%DIST%"
mkdir "%DIST%"
copy /y "%BUILD%\Release\CentralATS.exe" "%DIST%\" >nul
copy /y "%BUILD%\Release\central_ats_plugin.dll" "%DIST%\" >nul
copy /y "%BUILD%\Release\central_ats_screen.dll" "%DIST%\" >nul
copy /y "%BUILD%\mod\central_ats_tela.scs" "%DIST%\" >nul
rem area da tela do GPS de cada caminhao original (gerada dos arquivos do jogo por mapa\central-ats-telas.ts)
copy /y "%SRC%screen\central_ats_screen.ini" "%DIST%\" >nul
xcopy /e /i /q /y "%SRC%..\public" "%DIST%\ui" >nul
rem o mapa gerado (com as DLCs de quem gerou) nunca vai no pacote: cada um gera o seu (gerar_mapa.bat)
if exist "%DIST%\ui\mapa\ats.bin" del /q "%DIST%\ui\mapa\ats.bin"
if exist "%DIST%\ui\mapa\locais.json" del /q "%DIST%\ui\mapa\locais.json"
if exist "%DIST%\ui\mapa\ets2.bin" del /q "%DIST%\ui\mapa\ets2.bin"
if exist "%DIST%\ui\mapa\locais-ets2.json" del /q "%DIST%\ui\mapa\locais-ets2.json"
rem o gerador do mapa vai no pacote (Ajustes > Navegacao > Gerar mapa); precisa do TruckSim Maps aqui
call "%SRC%mapa\empacotar.bat" "%DIST%\mapa" || echo  Aviso: pacote sem o gerador do mapa.
rem scrcpy (apps do celular): github.com/Genymobile/scrcpy, deixado em %LOCALAPPDATA%\CentralATS\scrcpy
if exist "%LOCALAPPDATA%\CentralATS\scrcpy\scrcpy.exe" xcopy /e /i /q /y "%LOCALAPPDATA%\CentralATS\scrcpy" "%DIST%\scrcpy" >nul
rem o que vai dentro dos jogos, guardado junto do app: Ajustes > Instalacao instala/atualiza por ali
mkdir "%DIST%\jogo"
copy /y "%DIST%\central_ats_plugin.dll" "%DIST%\jogo\" >nul
copy /y "%DIST%\central_ats_screen.dll" "%DIST%\jogo\" >nul
copy /y "%DIST%\central_ats_screen.ini" "%DIST%\jogo\" >nul
copy /y "%DIST%\central_ats_tela.scs" "%DIST%\jogo\" >nul
copy /y "%SRC%instalar.bat" "%DIST%\" >nul
copy /y "%SRC%instalar.ps1" "%DIST%\" >nul
copy /y "%SRC%LEIA-ME.txt" "%DIST%\" >nul
rem instalador de um arquivo so (release\CentralATS-Setup.exe): assistente do Inno Setup 6 (janelas, icone,
rem escolha dos jogos, desinstalar pelo Windows); sem o Inno, o pacote antigo do IExpress (abre o cmd)
set VERSAO=0.8.2-beta
set VERSAONUM=0.8.2.0
set ISCC=
if exist "%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe" set ISCC=%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe
if exist "%ProgramFiles(x86)%\Inno Setup 6\ISCC.exe" set ISCC=%ProgramFiles(x86)%\Inno Setup 6\ISCC.exe
if defined ISCC (
  "%ISCC%" /Q "/DVersao=%VERSAO%" "/DVersaoNum=%VERSAONUM%" "/DDist=%DIST%" "/DSaida=%~dp0..\release" "%SRC%setup\CentralATS.iss" && echo  Instalador pronto: %~dp0..\release\CentralATS-Setup.exe || echo  Aviso: nao deu para montar o CentralATS-Setup.exe.
) else (
  echo  Inno Setup 6 nao encontrado: montando o instalador antigo ^(IExpress^). Instale com: winget install JRSoftware.InnoSetup
  powershell -NoProfile -ExecutionPolicy Bypass -File "%SRC%setup\montar_setup.ps1" -Dist "%DIST%" -Versao %VERSAO% || echo  Aviso: nao deu para montar o CentralATS-Setup.exe.
)
echo.
echo  Pronto! Pasta para instalar: %DIST%
echo.
goto fim
:erro
echo.
echo  A compilacao falhou. Veja as mensagens acima.
:fim
pause
