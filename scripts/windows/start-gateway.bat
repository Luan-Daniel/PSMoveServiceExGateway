@echo off
rem Inicia o psmsex-gateway no host A usando config\gateway.ini.
rem Argumentos extras sao repassados (ex.: start-gateway.bat -v).
setlocal
set "ROOT=%~dp0"
if not exist "%ROOT%bin\psmsex-gateway.exe" (
    echo [ERRO] bin\psmsex-gateway.exe nao encontrado. Rode este script de dentro da pasta do pacote.
    pause
    exit /b 1
)
title psmsex-gateway
"%ROOT%bin\psmsex-gateway.exe" --config "%ROOT%config\gateway.ini" %*
if errorlevel 1 (
    echo.
    echo O gateway terminou com erro. Veja as mensagens acima e o guia em docs\GUIA-DE-USO.md.
    pause
)
