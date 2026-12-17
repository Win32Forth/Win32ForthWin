@echo off
setlocal
cd /d "%~dp0.."

if not exist build\w32fwin.exe (
  echo build\w32fwin.exe is missing. Run build.bat first.
  exit /b 1
)
if not exist build\w32fwin-x64.exe (
  echo build\w32fwin-x64.exe is missing. Run build-x64.bat first.
  exit /b 1
)

set ZROOT=%~dp0..\..\Win32ForthZ
if not exist "%ZROOT%\build\tkernel.img" (
  echo tkernel.img is missing next to this tree.
  exit /b 1
)
if not exist "%ZROOT%\build\tkernel-x64.img" (
  echo tkernel-x64.img is missing next to this tree.
  exit /b 1
)
if not exist "%ZROOT%\Win32ForthZ\Resources\AutoLoad\autoload.fth" (
  echo Win32ForthZ Resources are missing.
  exit /b 1
)

set ISCC=%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe
if not exist "%ISCC%" set ISCC=%ProgramFiles(x86)%\Inno Setup 6\ISCC.exe
if not exist "%ISCC%" (
  echo Inno Setup 6 ISCC.exe was not found.
  exit /b 1
)

rem Stage on a local disk. WebDAV cannot create the nested payload
rem directories that robocopy asks for, and its default retry waits
rem 30 seconds a million times.
set PAYLOAD=%TEMP%\Win32ForthWin-payload
set PAYLOAD_ISS=%PAYLOAD:\=/%

call :stage arm64 w32fwin.exe tkernel.img
if errorlevel 1 exit /b 1
call :stage x64 w32fwin-x64.exe tkernel-x64.img
if errorlevel 1 exit /b 1

if not exist dist mkdir dist
"%ISCC%" /DArch=arm64 "/DPayload=%PAYLOAD_ISS%" "%~dp0Win32ForthWin.iss"
if errorlevel 1 exit /b 1
"%ISCC%" /DArch=x64 "/DPayload=%PAYLOAD_ISS%" "%~dp0Win32ForthWin.iss"
if errorlevel 1 exit /b 1
echo Installers are in dist\
exit /b 0

:stage
set TAG=%~1
set EXE=%~2
set IMG=%~3
if not exist "%PAYLOAD%" mkdir "%PAYLOAD%"
if exist "%PAYLOAD%\%TAG%" rmdir /s /q "%PAYLOAD%\%TAG%"
mkdir "%PAYLOAD%\%TAG%"
mkdir "%PAYLOAD%\%TAG%\build"
mkdir "%PAYLOAD%\%TAG%\Win32ForthZ"
mkdir "%PAYLOAD%\%TAG%\Win32ForthZ\Resources"
copy /y "build\%EXE%" "%PAYLOAD%\%TAG%\%EXE%" >nul
if errorlevel 1 exit /b 1
copy /y "%ZROOT%\build\%IMG%" "%PAYLOAD%\%TAG%\build\%IMG%" >nul
if errorlevel 1 exit /b 1
robocopy "%ZROOT%\Win32ForthZ\Resources" "%PAYLOAD%\%TAG%\Win32ForthZ\Resources" /E /R:2 /W:1 /NFL /NDL /NJH /NJS /NC /NS /NP
if errorlevel 8 exit /b 1
exit /b 0
