@echo off
rem Central ATS - monta a pasta mapa\ do pacote: o gerador do mapa completo que roda no PC do jogador.
rem Empacota o TruckSim Maps (github.com/truckermudgeon/maps, GPL-3.0) num script so com o esbuild.
rem Uso: empacotar.bat <pasta de destino> [<pasta do TruckSim Maps>]
setlocal
set DEST=%~1
set MAPS=%~2
if "%MAPS%"=="" set MAPS=%USERPROFILE%\CentralATS\ferramentas\maps
if "%DEST%"=="" goto uso
if not exist "%MAPS%\node_modules\.bin\esbuild.cmd" (
  echo  TruckSim Maps nao encontrado em "%MAPS%": o pacote sai sem o gerador do mapa.
  exit /b 1
)
if not exist "%DEST%" mkdir "%DEST%"
set ESB="%MAPS%\node_modules\.bin\esbuild.cmd"
set BAN=import { createRequire as __cr } from 'module'; const require = __cr(import.meta.url);
rem --ignore-annotations: as bibliotecas dizem "sideEffects: false", mas o io/write.ts ensina o JSON a gravar BigInt
call %ESB% "%MAPS%\packages\clis\parser\index.ts" --bundle --platform=node --format=esm --target=node18 --ignore-annotations --outfile="%DEST%\parser.mjs" "--banner:js=%BAN%" --log-level=error || exit /b 1
copy /y "%~dp0central-ats-export.ts" "%MAPS%\packages\clis\generator\" >nul
call %ESB% "%MAPS%\packages\clis\generator\central-ats-export.ts" --bundle --platform=node --format=esm --target=node18 --ignore-annotations --outfile="%DEST%\exportar.mjs" "--banner:js=%BAN%" --log-level=error || exit /b 1
rem os modulos nativos (cityhash, gdeflate) ficam ao lado do parser.mjs
node -e "const f=process.argv[1],fs=require('fs');fs.writeFileSync(f,fs.readFileSync(f,'utf8').replace(/require2\(\"bindings\"\)/g,'((n) => require2(require2(\"path\").join(require2(\"path\").dirname(process.argv[1]), n + \".node\")))'))" "%DEST%\parser.mjs" || exit /b 1
copy /y "%MAPS%\packages\clis\parser\build\Release\cityhash.node" "%DEST%\" >nul
copy /y "%MAPS%\packages\clis\parser\build\Release\gdeflate.node" "%DEST%\" >nul
copy /y "%~dp0gerar.js" "%DEST%\" >nul
copy /y "%~dp0central-ats-locais.js" "%DEST%\" >nul
copy /y "%MAPS%\LICENSE" "%DEST%\LICENSE-TruckSim-Maps.txt" >nul
> "%DEST%\LEIA-ME.txt" echo Gerador do mapa da Central ATS. Usa o TruckSim Maps (GPL-3.0): codigo-fonte em github.com/truckermudgeon/maps
>> "%DEST%\LEIA-ME.txt" echo e em github.com/centraldegabine-dotcom/centraldegabine (nativo/mapa). Rode pela Central: Ajustes ^> Navegacao ^> Gerar mapa.
echo  Gerador do mapa pronto em %DEST%
exit /b 0
:uso
echo uso: empacotar.bat ^<destino^> [^<pasta do TruckSim Maps^>]
exit /b 2
