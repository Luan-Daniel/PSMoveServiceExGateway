@echo off
rem Testa se um PSMoveServiceEx responde corretamente.
rem   probe.bat                      -> testa 127.0.0.1:9512 (PSMS local, ou o psmsex-client neste PC)
rem   probe.bat 192.168.0.10:9512    -> testa outro endereco
setlocal
set "ROOT=%~dp0"
set "TARGET=%~1"
if "%TARGET%"=="" set "TARGET=127.0.0.1:9512"
"%ROOT%bin\psmsex-probe.exe" --server %TARGET%
echo.
pause
