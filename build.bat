@echo off
setlocal
cd /d "%~dp0"

rem Same ARM64 Build Tools layout as EditForthWin. Skip vcvarsall when
rem this prompt already has armasm64 on PATH.
where armasm64 >nul 2>&1
if errorlevel 1 (
  call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" arm64
  if errorlevel 1 (
    echo Could not find armasm64. Open the ARM64 developer prompt, or edit the vcvarsall path in build.bat.
    exit /b 1
  )
)

if not exist build mkdir build
armasm64 -nologo -o build\win_enter.obj host\win_enter.asm
if errorlevel 1 exit /b 1

rem /GUARD:NO is required. The image NEXT is an indirect branch into the
rem mapped dictionary, which is not a CFG call target.
cl /nologo /W3 /std:c11 /O2 /Fe:build\w32fwin.exe /Fo:build\ host\win_load.c build\win_enter.obj /link /SUBSYSTEM:CONSOLE /GUARD:NO
if errorlevel 1 exit /b 1

echo Built build\w32fwin.exe
exit /b 0
