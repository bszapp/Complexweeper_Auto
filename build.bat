@echo off
setlocal EnableDelayedExpansion
cd /d "%~dp0"

set "ZIG=%~1"
if "%ZIG%"=="" set "ZIG=zig"

"%ZIG%" version >nul 2>&1
if errorlevel 1 (
  echo Zig 0.14.1 is required.
  exit /b 1
)

rem Parse lib_dir from `zig env`; JSON escapes backslashes as double backslashes.
set "LIBDIR="
for /f "usebackq tokens=* delims=" %%L in (`"%ZIG%" env`) do (
  set "LINE=%%L"
  if "!LINE:ZIG_=!"=="!LINE!" if not "!LINE:lib_dir=!"=="!LINE!" (
    set "V=!LINE:*lib_dir=!"
    set "V=!V:~3!"
    set "V=!V:~0,-2!"
    set "V=!V:"=!"
    set "LIBDIR=!V:\\=\!"
  )
)
if not defined LIBDIR (
  echo Failed to read lib_dir from zig env.
  exit /b 1
)

"%ZIG%" dlltool -d src/core/msvcrt.def -D msvcrt.dll -l msvcrt.lib -m i386:x86-64
if errorlevel 1 goto :fail
"%ZIG%" dlltool -d src/core/advapi32.def -D advapi32.dll -l advapi32.lib -m i386:x86-64
if errorlevel 1 goto :fail

rem ReleaseSmall + LTO + stripped symbols minimize the executable. No unwind
rem tables or frame pointers are needed: the program uses no exception handling.
"%ZIG%" build-exe src/main.zig src/vision/fractional.c src/solver/native_count.c src/solver/policy.c src/solver/local_eliminate.c src/core/uiaccess.c src/core/crt_compat.c app.manifest msvcrt.lib advapi32.lib -I "%LIBDIR%\include" -I "%LIBDIR%\libc\include\x86_64-windows-gnu" -I "%LIBDIR%\libc\include\generic-mingw" -I "%LIBDIR%\libc\include\x86_64-windows-any" -I "%LIBDIR%\libc\include\any-windows-any" -D _WIN32_WINNT=0x0601 -D __MSVCRT_VERSION__=0xE00 -target x86_64-windows.win7-gnu -O ReleaseSmall -fstrip -fno-unwind-tables -fomit-frame-pointer -flto --name Complexweeper_Auto --subsystem windows
if errorlevel 1 goto :fail

del msvcrt.lib advapi32.lib Complexweeper_Auto.exe.obj Complexweeper_Auto.pdb 2>nul
echo Build OK.
exit /b 0

:fail
del msvcrt.lib advapi32.lib Complexweeper_Auto.exe.obj Complexweeper_Auto.pdb 2>nul
echo Build failed.
exit /b 1
