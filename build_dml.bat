@echo off
setlocal EnableExtensions DisableDelayedExpansion
if /i "%~1"=="--help" goto help
if /i "%~1"=="/?" goto help
pushd "%~dp0" || exit /b 1
chcp 65001 >nul
where powershell.exe >nul 2>nul
if errorlevel 1 (
    echo Windows PowerShell 5.1 is required. Restore Windows PowerShell in Windows or add %%SystemRoot%%\System32\WindowsPowerShell\v1.0 to PATH.
    echo https://learn.microsoft.com/powershell/scripting/windows-powershell/install/installing-windows-powershell
    pause
    popd
    exit /b 1
)
set "PROMPT_ARG="
if "%~1"=="" set "PROMPT_ARG=-InteractiveCheck"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File ".\tools\build_dml.ps1" %PROMPT_ARG% %*
set "RESULT=%ERRORLEVEL%"
if not "%RESULT%"=="0" echo [dml] Stopped with code %RESULT%. See the first error above.
popd
if "%~1"=="" pause
exit /b %RESULT%
:help
echo build_dml.bat [-CheckOnly] [-NonInteractive] [-Configuration Release] [-UseLatestPackages]
exit /b 0
