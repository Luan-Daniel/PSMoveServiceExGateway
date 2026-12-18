@echo off
rem Inicia o psmsex-client nos hosts B/C usando config\client.ini.
rem Argumentos extras sao repassados (ex.: start-client.bat --gateway 192.168.0.20:9513).
setlocal
set "ROOT=%~dp0"
if not exist "%ROOT%bin\psmsex-client.exe" (
    echo [ERRO] bin\psmsex-client.exe nao encontrado. Rode este script de dentro da pasta do pacote.
    pause
    exit /b 1
)
tasklist /FI "IMAGENAME eq PSMoveService.exe" 2>nul | find /I "PSMoveService.exe" >nul
if not errorlevel 1 (
    echo [AVISO] O PSMoveService.exe esta aberto neste PC. Feche-o: o cliente precisa da porta 9512.
    pause
    exit /b 1
)
title psmsex-client
"%ROOT%bin\psmsex-client.exe" --config "%ROOT%config\client.ini" %*
if errorlevel 1 (
    echo.
    echo O cliente terminou com erro. Veja as mensagens acima e o guia em docs\GUIA-DE-USO.md.
    pause
)
