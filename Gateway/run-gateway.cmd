@echo off
rem Used by the background task (install-service.ps1): runs the gateway and restarts it
rem five seconds after it stops for any reason. For interactive use, run start-gateway.cmd.
cd /d "%~dp0"
:loop
"%SIMSPARK_NODE%" server.js
timeout /t 5 /nobreak >nul
goto loop
