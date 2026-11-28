@echo off
setlocal EnableDelayedExpansion
cd /d "%~dp0"

set "ZIG=%~1"
if "%ZIG%"=="" set "ZIG=zig"

rem Controlled performance rollback. Default restores speed optimization
rem and disables LTO, while retaining the existing Win7 CRT imports.
rem Usage: build.bat [zig.exe] [fast|native|fast-lto|small|stock]
set "MODE=%~2"
if not defined MODE set "MODE=fast"
set "OPT=ReleaseFast"
set "LTO=-fno-lto"
set "CRT=compat"
set "CPU="
set "SOLVER_CFLAGS=-cflags -fno-fast-math -ffp-contract=off --"
set "RESET_CFLAGS=-cflags --"
if /i "%MODE%"=="fast" goto :mode_ready
if /i "%MODE%"=="native" (
  rem Host-specific CPU instructions; use fast for portability.
  set "CPU=-mcpu native"
  goto :mode_ready
)
if /i "%MODE%"=="fast-lto" (
  set "LTO=-flto"
  goto :mode_ready
)
if /i "%MODE%"=="small" (
  set "OPT=ReleaseSmall"
  set "LTO=-flto"
  goto :mode_ready
)
if /i "%MODE%"=="stock" (
  set "CRT=stock"
  goto :mode_ready
)
echo Unknown profile: %MODE%
echo Usage: build.bat [zig.exe] [fast^|native^|fast-lto^|small^|stock]
exit /b 2

:mode_ready
echo Build profile=%MODE% optimize=%OPT% lto=%LTO% crt=%CRT% cpu=%CPU%

"%ZIG%" version >nul 2>&1
if errorlevel 1 (
  echo Zig 0.14.1 is required.
  exit /b 1
)

rem Both CRT paths retain the current application manifest and Win7 target.
rem Only stock uses Zig's default C runtime; it is a diagnostic alternative,
rem not a guarantee of CRT availability on unpatched Windows 7.
if /i "%CRT%"=="stock" goto :advapi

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
:advapi
"%ZIG%" dlltool -d src/core/advapi32.def -D advapi32.dll -l advapi32.lib -m i386:x86-64
if errorlevel 1 goto :fail

if /i "%CRT%"=="stock" goto :build_stock

rem Keep existing imports and source files; vary only optimization and LTO.
"%ZIG%" build-exe src/main.zig src/vision/fractional.c %SOLVER_CFLAGS% src/solver/native_count.c src/solver/policy.c src/solver/local_eliminate.c %RESET_CFLAGS% src/core/uiaccess.c src/core/crt_compat.c app.manifest msvcrt.lib advapi32.lib -I "%LIBDIR%\include" -I "%LIBDIR%\libc\include\x86_64-windows-gnu" -I "%LIBDIR%\libc\include\generic-mingw" -I "%LIBDIR%\libc\include\x86_64-windows-any" -I "%LIBDIR%\libc\include\any-windows-any" -D _WIN32_WINNT=0x0601 -D __MSVCRT_VERSION__=0xE00 -target x86_64-windows.win7-gnu %CPU% -O %OPT% -fstrip -fno-unwind-tables -fomit-frame-pointer %LTO% --name Complexweeper_Auto --subsystem windows
if errorlevel 1 goto :fail
goto :success

:build_stock
rem Comparison with the previous speed-oriented Zig -lc build. Do not
rem link both CRTs or compile the compatibility math definitions here.
"%ZIG%" build-exe src/main.zig src/vision/fractional.c %SOLVER_CFLAGS% src/solver/native_count.c src/solver/policy.c src/solver/local_eliminate.c %RESET_CFLAGS% src/core/uiaccess.c app.manifest advapi32.lib -lc -D _WIN32_WINNT=0x0601 -target x86_64-windows.win7-gnu %CPU% -O %OPT% -fstrip -fno-unwind-tables -fomit-frame-pointer %LTO% --name Complexweeper_Auto --subsystem windows
if errorlevel 1 goto :fail

:success
del msvcrt.lib advapi32.lib Complexweeper_Auto.exe.obj Complexweeper_Auto.pdb 2>nul
echo Build OK. Profile=%MODE%
exit /b 0

:fail
del msvcrt.lib advapi32.lib Complexweeper_Auto.exe.obj Complexweeper_Auto.pdb 2>nul
echo Build failed.
exit /b 1
