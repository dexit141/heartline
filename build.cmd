@echo off
setlocal
rem Builds heartline.asi for ViceHook. Keep this file next to heartline.cpp.
rem It searches this folder (and all subfolders), then the parent folder, for the ViceHook SDK:
rem   main.h + nativecaller.h  (the include folder)   and   ViceHook.lib
rem To skip the search, set VH_INC and VH_LIB yourself before running.
set "HERE=%~dp0"

if defined VH_INC goto have_inc
for /f "delims=" %%I in ('dir /s /b "%HERE%main.h" 2^>nul') do if not defined VH_INC if exist "%%~dpInativecaller.h" set "VH_INC=%%~dpI"
if defined VH_INC goto have_inc
for /f "delims=" %%I in ('dir /s /b "%HERE%..\main.h" 2^>nul') do if not defined VH_INC if exist "%%~dpInativecaller.h" set "VH_INC=%%~dpI"
:have_inc

if defined VH_LIB goto have_lib
for /f "delims=" %%I in ('dir /s /b "%HERE%ViceHook.lib" 2^>nul') do if not defined VH_LIB set "VH_LIB=%%I"
if defined VH_LIB goto have_lib
for /f "delims=" %%I in ('dir /s /b "%HERE%..\ViceHook.lib" 2^>nul') do if not defined VH_LIB set "VH_LIB=%%I"
:have_lib

if not defined VH_INC echo Could not find main.h together with nativecaller.h. Set VH_INC to the folder that holds them.
if not defined VH_LIB echo Could not find ViceHook.lib. Set VH_LIB to its full path.
if not defined VH_INC exit /b 1
if not defined VH_LIB exit /b 1

if "%VH_INC:~-1%"=="\" set "VH_INC=%VH_INC:~0,-1%"
echo Headers: %VH_INC%
echo Library: %VH_LIB%

call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 echo Edit the vcvars64.bat path in build.cmd for your Visual Studio.
if errorlevel 1 exit /b 1

cl /nologo /LD /std:c++17 /O2 /EHsc /W3 /I"%VH_INC%" "%HERE%heartline.cpp" /Fe:"%HERE%heartline.asi" /link "%VH_LIB%" user32.lib
if errorlevel 1 exit /b 1
del "%HERE%heartline.obj" "%HERE%heartline.exp" "%HERE%heartline.lib" 2>nul
echo Built heartline.asi
