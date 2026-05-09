@echo off
setlocal enabledelayedexpansion

for %%a in (%*) do set "%%~a=1"
if not "%release%"=="1" set DEBUG=1
if "%debug%"=="1"   set RELEASE=0 && echo [debug mode]
if "%release%"=="1" set DEBUG=0 && echo [release mode]
if "%asan%"=="1"    set OTHER_COMPILE_FLAGS=/fsanitize=address && echo [asan enabled]


if exist "build" (
    REM Copy updated imgui.ini file
    xcopy ".\build\config" ".\config" /E /I /Y
    rmdir /s /q "build"
)
mkdir build

set COMMON_COMPILER_FLAGS=/nologo /WX /W4 /wd4189 /wd4100 /wd4201 /wd4505 /GR- /GS %OTHER_COMPILE_FLAGS%
set COMMON_LINKER_FLAGS=/INCREMENTAL:NO /OPT:REF /SUBSYSTEM:WINDOWS

if "%RELEASE%"=="1" (
    set CL=%COMMON_COMPILER_FLAGS% /O2 /Oi /DNDEBUG
    set LINK=%COMMON_LINKER_FLAGS%
) else (
    set CL=%COMMON_COMPILER_FLAGS% /Zi /FC /Fm /Od /DDEBUG /D_CRT_SECURE_NO_WARNINGS
    set LINK=%COMMON_LINKER_FLAGS%
)

pushd build
set SRC_FILES=../src/platform.cpp ../src/application.cpp
set INCLUDE_DIRS=/I"../vendor/imgui/include"
set LIBS=../vendor/imgui/lib/imgui.lib
set LIB_PATHS=

cl.exe %SRC_FILES% %INCLUDE_DIRS% /link %LIB_PATHS% %LIBS% /OUT:App.exe || exit /b 1
echo [Compiled successfully]

if "%RELEASE%"=="1" del *.obj *.res >nul
popd build

REM Copy assets and configs
xcopy ".\assets" ".\build\assets" /E /I /Y
xcopy ".\config" ".\build\config" /E /I /Y

