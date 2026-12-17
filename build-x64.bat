@echo off
setlocal
cd /d "%~dp0"

rem ARM64-hosted tools that emit x64. Same vcvarsall argument as
rem EditForthWin\build-x64.bat. Do not use vcvarsall x64 on this guest.
where ml64 >nul 2>&1
if errorlevel 1 (
  call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" arm64_x64
  if errorlevel 1 (
    echo Could not find ml64. Open the ARM64 developer prompt, or edit the vcvarsall path in build-x64.bat.
    exit /b 1
  )
)

if not exist build mkdir build
ml64 /nologo /c /Fo build\win_enter_x64.obj host\win_enter_x64.asm
if errorlevel 1 exit /b 1

rem /GUARD:NO is required. Image NEXT is an indirect jump into the
rem mapped dictionary, which is not a CFG call target.
cl /nologo /W3 /std:c11 /O2 /Fe:build\w32fwin-x64.exe /Fo:build\ host\win_load.c build\win_enter_x64.obj /link /SUBSYSTEM:CONSOLE /GUARD:NO
if errorlevel 1 exit /b 1

echo Built build\w32fwin-x64.exe
exit /b 0
