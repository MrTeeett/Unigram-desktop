@echo off
setlocal
set "CMAKE_BUILD_PARALLEL_LEVEL=2"
set "CARGO_BUILD_JOBS=2"

for /f "usebackq delims=" %%I in ("%~1") do set "UNIGRAM_VS=%%I"
if not defined UNIGRAM_VS exit /b 1
call "%UNIGRAM_VS%\VC\Auxiliary\Build\vcvarsall.bat" x64 10.0.26100.0 -vcvars_ver=14.44
if errorlevel 1 exit /b %errorlevel%

if /i "%~2"=="libraries" (
    call Telegram\build\prepare\win.bat silent qt6
    exit /b
)

if not defined TELEGRAM_APP_ID exit /b 1
if not defined TELEGRAM_APP_HASH exit /b 1
set "CL=/Zc:inline"
call Telegram\configure.bat qt6 -G "Ninja Multi-Config" ^
    -D CMAKE_VS_PLATFORM_NAME=x64 ^
    -D CMAKE_CONFIGURATION_TYPES=Release ^
    -D CMAKE_MSVC_DEBUG_INFORMATION_FORMAT= ^
    -D DESKTOP_APP_ENABLE_LTO=OFF ^
    -D DESKTOP_APP_DISABLE_AUTOUPDATE=ON ^
    -D TDESKTOP_API_TEST=OFF ^
    -D TDESKTOP_API_ID=%TELEGRAM_APP_ID% ^
    -D TDESKTOP_API_HASH=%TELEGRAM_APP_HASH%
if errorlevel 1 exit /b %errorlevel%
cmake --build out --config Release --target Telegram --parallel 2
exit /b %errorlevel%
