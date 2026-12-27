@echo off
rem Builds build\livewall.exe with MSVC. No C runtime, no installer.
setlocal
cd /d "%~dp0"

where cl >nul 2>nul && goto :have_cl
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if defined VSDIR call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
where cl >nul 2>nul || (echo MSVC not found. Install "Desktop development with C++". & exit /b 1)
:have_cl

if not exist build mkdir build
set SH=src\shaders

rem Shaders are compiled now and embedded, so the app never needs the HLSL compiler
rem (except for user-supplied .hlsl files).
fxc /nologo /T vs_4_0 /E vs_main /O3 /Vn g_vs /Fh build\vs.h %SH%\fullscreen.hlsl >nul || exit /b 1
rem The 3D stage: one file, nineteen programs. And the looks drawn from it, two programs each.
for %%s in (vs_model vs_shadow vs_moving vs_moving_shadow) do (
    fxc /nologo /T vs_4_0 /E %%s /O3 /Qstrip_reflect /Vn g_%%s /Fh build\%%s.h %SH%\stage.hlsl >nul || exit /b 1
)
for %%s in (ps_model ps_room ps_above ps_contact ps_dark ps_fall ps_seen ps_veil ps_cover ps_place ps_settle ps_glass ps_behind ps_tint ps_pane) do (
    fxc /nologo /T ps_4_0 /E %%s /O3 /Qstrip_reflect /Vn g_%%s /Fh build\%%s.h %SH%\stage.hlsl >nul || exit /b 1
)
for %%s in (0 1 2 3 4 5 6 7 8 9 10 11) do (
    fxc /nologo /T ps_4_0 /E ps_main /O3 /Qstrip_reflect /D NR=%%s /Fo build\room%%s.cso %SH%\rooms.hlsl >nul || exit /b 1
)
for %%s in (ps_dots_first ps_dots ps_letters_first ps_letters ps_pencil_first ps_pencil ps_pixels_first ps_pixels) do (
    fxc /nologo /T ps_4_0 /E %%s /O3 /Qstrip_reflect /Vn g_%%s /Fh build\%%s.h %SH%\looks.hlsl >nul || exit /b 1
)
for %%s in (aurora dunes nightsky wave halo ripples glowgrid blit dim fade) do (
    fxc /nologo /T ps_4_0 /E ps_main /O3 /I %SH% /Vn g_ps_%%s /Fh build\ps_%%s.h %SH%\%%s.hlsl >nul || exit /b 1
)

rem /DEPENDENTLOADFLAG:0x800 (LOAD_LIBRARY_SEARCH_SYSTEM32): the DLLs livewall links
rem against are only ever taken from System32, never from the folder livewall.exe is
rem in, so a harmful DLL saved next to it (say, in Downloads) can't be loaded.

rem /Zi /DEBUG: build\livewall.pdb, the symbols that turn a crash report's "livewall.exe+0x1A2B3"
rem into a function and line (tools\crash.ps1). It is kept with each release, not shipped;
rem /PDBALTPATH puts only its file name in the exe, not this folder. The code is the same.

rem livewall's own scene files, packed and compressed into one resource. Only the scene helper unpacks it
rem (scenepack.c); the engine never loads it.
cl /nologo /O1 /W3 tools\pack.c /Fobuild\ /Fe:build\pack.exe >nul || exit /b 1
rem The rooms' programs, 540 KB, pack down to a tenth; only the room that shows is unpacked (room.c).
set ROOMS=
for %%s in (0 1 2 3 4 5 6 7 8 9 10 11) do call set ROOMS=%%ROOMS%% build\room%%s.cso
build\pack.exe build\roomps.bin %ROOMS% || exit /b 1
build\pack.exe build\scenes.bin src\native\base.pkg src\scene\base_random.bin || exit /b 1
rem The free fonts scenes use, with their licences: unpacked only when a scene asks for one.
set FONTS=
for %%f in (8bitOperatorPlus8-Regular.ttf Monofur-PK7og.ttf PermanentMarker-Regular.ttf PoiretOne-Regular.ttf Segment7Standard.otf livewall-round.ttf livewall-segment.ttf LICENSES.txt monof_tt-be11.txt) do call set FONTS=%%FONTS%% src\scene\fonts\%%f
build\pack.exe build\fonts.bin %FONTS% || exit /b 1

rem File details (product name and version), shown in Explorer and required for code signing.
rc /nologo /Isrc /Ibuild /fo build\livewall.res src\livewall.rc || exit /b 1

rem How FreeType is set up (tools\freetype).
set FT="/DFT_CONFIG_OPTIONS_H=<ftoption_lw.h>" "/DFT_CONFIG_MODULES_H=<ftmodule_lw.h>" "/DFT_CONFIG_STANDARD_LIBRARY_H=<ftstdlib_lw.h>" /Itools\freetype /Ithird_party\freetype\include
rem What it is built with that others wrote: QuickJS (the scenes' scripts) and FreeType (their text). They don't change
rem with livewall, so they are made once; delete build\third to make them again.
if not exist build\third\freetype.lib call :third || exit /b 1

rem The scene player in C (docs\NATIVE_SCENES.md), its sums done as written (no /fp:fast): small, except the two
rem files that work out particles, made again for speed.
if not exist build\native mkdir build\native
set NATIVE=/nologo /c /utf-8 /GS- /Gy /Zl /W4 /wd4201 /wd4204 /wd4221 /wd4706 /Zi /Fdbuild\native\ /Fobuild\native\ %FT%
cl %NATIVE% /O1 src\native\*.c || exit /b 1
cl %NATIVE% /O2 src\native\particles.c src\native\maths.c src\native\tex.c || exit /b 1

rem The two need parts of a C library: Windows' own (ucrtbase.dll), which is only loaded in the scene helper
rem (/DELAYLOAD, src\libc.c). The engine never calls it.
set CRT=ucrt.lib chkstk.obj
for %%f in (heap math runtime stdio string time utility) do call set "CRT=%%CRT%% /DELAYLOAD:api-ms-win-crt-%%f-l1-1-0.dll"

cl /nologo /utf-8 /O1 /GS- /Gy /Zl /W4 /wd4201 /fp:fast /GR- /EHs-c- /Zc:threadSafeInit- /Zi /Fdbuild\ ^
   /Ibuild /Isrc src\*.c src\*.cpp build\native\*.obj build\third\quickjs.lib build\third\freetype.lib build\livewall.res /Fobuild\ /Fe:build\livewall.exe ^
   /link /NODEFAULTLIB /ENTRY:entry /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF /DEPENDENTLOADFLAG:0x800 ^
   /DEBUG /PDBALTPATH:%%_PDB%% ^
   kernel32.lib user32.lib gdi32.lib shell32.lib ole32.lib oleaut32.lib advapi32.lib uuid.lib ^
   dwmapi.lib wtsapi32.lib d3d11.lib dxgi.lib dxguid.lib mfplat.lib mfuuid.lib windowscodecs.lib ^
   d2d1.lib dwrite.lib runtimeobject.lib %CRT% || exit /b 1

for %%f in (build\livewall.exe) do echo Built %%f (%%~zf bytes)
exit /b 0

:third
if not exist build\third mkdir build\third
set T=/nologo /c /O1 /GS- /Gy /Zl /W0 /utf-8 /Fdbuild\third\
set L=
for %%f in (quickjs cutils dtoa libregexp libunicode) do (
    cl %T% /FI msvc.h /DLW_NO_ATOMICS /DCONFIG_VERSION=\"lw\" /Ithird_party\quickjs third_party\quickjs\%%f.c /Fobuild\third\q_%%f.obj || exit /b 1
    call set L=%%L%% build\third\q_%%f.obj
)
lib /nologo /out:build\third\quickjs.lib %L% || exit /b 1
set L=
for %%f in (base\ftsystem base\ftinit base\ftdebug base\ftbase base\ftmm base\ftbitmap autofit\autofit truetype\truetype cff\cff ^
            psaux\psaux psnames\psnames pshinter\pshinter sfnt\sfnt smooth\smooth) do (
    cl %T% /DFT2_BUILD_LIBRARY %FT% third_party\freetype\src\%%f.c /Fobuild\third\f_%%~nf.obj || exit /b 1
    call set L=%%L%% build\third\f_%%~nf.obj
)
lib /nologo /out:build\third\freetype.lib %L% || exit /b 1
exit /b 0
