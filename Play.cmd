@echo off
setlocal DisableDelayedExpansion
set "host="
cd /d "%~dp0"
set "STL_DEFAULT_WINDOWED=1"
if exist "stl.exe" (
  set "host=%CD%\stl.exe"
  set "game=%CD%\game"
) else (
  if not defined STL_HOME if exist "work\local\build\host\stl.exe" set "STL_HOME=%CD%\work\local"
  if not defined STL_HOME set "STL_HOME=%LOCALAPPDATA%\Star Trek Legacy"
  if not defined STL_UCRT64 set "STL_UCRT64=C:\msys64\ucrt64"
)
if not defined host (
  set "PATH=%STL_UCRT64%\bin;%PATH%"
  set "host=%STL_HOME%\build\host\stl.exe"
  set "game=%STL_HOME%\game"
  if not "%STL_STOCK%"=="1" if exist "work\picard\game\skirmish-pack.txt" (
    set "game=%CD%\work\picard\game"
    if not defined STL_USER set "STL_USER=%STL_HOME%\User"
  )
)
if not exist "%host%" (
  echo Missing stl.exe. See the Windows section of README.md.
  exit /b 1
)
if not exist "%game%\Legacy.exe" (
  echo Missing game data in "%game%".
  exit /b 1
)
"%host%" --game "%game%" --run %*
exit /b %errorlevel%
