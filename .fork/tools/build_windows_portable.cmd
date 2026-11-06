@echo off
setlocal
set "unigram_build_dir=%~1"
if not defined unigram_build_dir set "unigram_build_dir=%~dp0..\..\out-qt6"
set "unigram_configuration=%~2"
if not defined unigram_configuration set "unigram_configuration=Debug"
if /i not "%unigram_configuration%"=="Debug" if /i not "%unigram_configuration%"=="Release" if /i not "%unigram_configuration%"=="RelWithDebInfo" exit /b 2
if not exist "%unigram_build_dir%\CMakeCache.txt" (
    echo Configure the build directory first: %unigram_build_dir%
    exit /b 2
)
if defined VSCMD_VER goto unigram_build
set "unigram_visual_studio="
for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "unigram_visual_studio=%%I"
if not defined unigram_visual_studio for %%Y in (18 2026 2022) do for %%E in (Community Professional Enterprise BuildTools) do if not defined unigram_visual_studio if exist "%ProgramFiles%\Microsoft Visual Studio\%%Y\%%E\VC\Auxiliary\Build\vcvarsall.bat" set "unigram_visual_studio=%ProgramFiles%\Microsoft Visual Studio\%%Y\%%E"
if not defined unigram_visual_studio (
    echo Cannot find Visual Studio C++ build tools. Run from an x64 Native Tools prompt.
    exit /b 2
)
call "%unigram_visual_studio%\VC\Auxiliary\Build\vcvarsall.bat" x64 -vcvars_ver=14.44
if errorlevel 1 exit /b 2
:unigram_build
set "unigram_cmake="
for /f "tokens=1,* delims==" %%A in ('findstr /b "CMAKE_COMMAND:INTERNAL=" "%unigram_build_dir%\CMakeCache.txt"') do set "unigram_cmake=%%B"
if not defined unigram_cmake (
    echo CMAKE_COMMAND was not found in the build cache.
    exit /b 2
)
"%unigram_cmake%" --build "%unigram_build_dir%" --config "%unigram_configuration%" --target unigram_windows_portable --parallel 1
exit /b %errorlevel%
