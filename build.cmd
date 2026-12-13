@echo off
setlocal
rem Builds karma_control.asi for ViceHook. Put this file next to karma_control.cpp and run it.
rem It looks for the ViceHook SDK (main.h and ViceHook.lib) in this folder, below it, and in the parent folder.
rem To skip the search, set VH_INC and VH_LIB yourself before running.
 
if not defined VH_INC (
  for %%D in ("%~dp0" "%~dp0..\") do (
    if not defined VH_INC for /r "%%~D" %%F in (main.h) do if exist "%%~dpFnativecaller.h" if not defined VH_INC set "VH_INC=%%~dpF"
  )
)
if not defined VH_LIB (
  for %%D in ("%~dp0" "%~dp0..\") do (
    if not defined VH_LIB for /r "%%~D" %%F in (ViceHook.lib) do if not defined VH_LIB set "VH_LIB=%%F"
  )
)
if not defined VH_INC ( echo Could not find main.h + nativecaller.h. Set VH_INC to the folder that holds them. & exit /b 1 )
if not defined VH_LIB ( echo Could not find ViceHook.lib. Set VH_LIB to its full path. & exit /b 1 )
if "%VH_INC:~-1%"=="\" set "VH_INC=%VH_INC:~0,-1%"
echo Headers: %VH_INC%
echo Library: %VH_LIB%
 
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" || ( echo Edit the vcvars64.bat path in build.cmd for your Visual Studio. & exit /b 1 )
cl /nologo /LD /std:c++17 /O2 /EHsc /W3 /I"%VH_INC%" "%~dp0karma_control.cpp" /Fe:"%~dp0karma_control.asi" /link "%VH_LIB%" user32.lib || exit /b 1
del "%~dp0karma_control.obj" "%~dp0karma_control.exp" "%~dp0karma_control.lib" 2>nul
echo Built karma_control.asi
 