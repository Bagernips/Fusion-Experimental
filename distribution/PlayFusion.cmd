@echo off
setlocal EnableExtensions DisableDelayedExpansion
pushd "%~dp0" || exit /b 1
where python.exe >nul 2>nul
if errorlevel 1 goto missing
python.exe -B -c "import sys;sys.exit(sys.version_info < (3,11))" >nul 2>nul
if errorlevel 1 goto missing
python.exe -B launch.py %*
set "rc=%errorlevel%"
if not "%rc%"=="0" if "%~1"=="" pause
popd
exit /b %rc%
:missing
echo Install Python 3.11 or later with Tk and add python.exe to PATH.
if "%~1"=="" pause
popd
exit /b 1
