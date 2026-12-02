@echo off
rem One-click time sync for lab6 (UART time calibration).
rem Double-click to send PC local time to the board.
rem Usage: set_time.bat [COM3 | -DryRun]

setlocal
set "ARG1=%~1"
set "PS=powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0set_time.ps1""

if /I "%ARG1%"=="-DryRun" (
    %PS% -DryRun
    goto :done
)
if "%ARG1%"=="" (
    %PS%
    goto :done
)
%PS% -Port %ARG1%

:done
echo.
if /I not "%ARG1%"=="-DryRun" pause
