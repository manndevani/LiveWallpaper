@echo off
rem Builds src\scene\freetype.wasm, FreeType for the scene player's text. Run it only when this folder
rem changes: the result is kept in the repository, so build.bat and CI never need these tools.
rem Needs, unpacked into build\tools:
rem   FreeType 2.15.0  https://download.savannah.gnu.org/releases/freetype/freetype-2.15.0.tar.xz
rem                    sha256 93cd47eb719c325107f2d3cf087d06299e944c3b48a40b55537302304dea1dd5
rem   Zig 0.17.1       https://ziglang.org/download/0.17.1/zig-x86_64-windows-0.17.1.zip
rem                    sha256 b03f477a1943673e02aca0f570e8030dffd536ce1f45cbc4d3326ec31159562e
setlocal
cd /d "%~dp0..\.."
set FT=build\tools\freetype-2.15.0
set ZIG=build\tools\zig-x86_64-windows-0.17.1\zig.exe
if not exist %FT%\src (echo FreeType not found in %FT% & exit /b 1)
if not exist %ZIG% (echo Zig not found: %ZIG% & exit /b 1)
%ZIG% cc -target wasm32-wasi -Os -flto -DFT2_BUILD_LIBRARY ^
  "-DFT_CONFIG_OPTIONS_H=<ftoption_lw.h>" "-DFT_CONFIG_MODULES_H=<ftmodule_lw.h>" "-DFT_CONFIG_STANDARD_LIBRARY_H=<ftstdlib_lw.h>" ^
  -Itools\freetype -I%FT%\include -mexec-model=reactor -Wl,--strip-all -Wl,--export-memory ^
  -o src\scene\freetype.wasm tools\freetype\lwft.c ^
  %FT%\src\base\ftsystem.c %FT%\src\base\ftinit.c %FT%\src\base\ftdebug.c %FT%\src\base\ftbase.c %FT%\src\base\ftmm.c %FT%\src\base\ftbitmap.c ^
  %FT%\src\autofit\autofit.c %FT%\src\truetype\truetype.c %FT%\src\cff\cff.c %FT%\src\psaux\psaux.c ^
  %FT%\src\psnames\psnames.c %FT%\src\pshinter\pshinter.c %FT%\src\sfnt\sfnt.c %FT%\src\smooth\smooth.c || exit /b 1
for %%f in (src\scene\freetype.wasm) do echo Built %%f (%%~zf bytes)
