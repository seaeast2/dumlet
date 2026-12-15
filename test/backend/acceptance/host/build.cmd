@echo off
setlocal
rem Use the matching Visual Studio developer prompt after building dumlet.sln.
pushd "%~dp0..\..\..\.."
set "cfg=%~1"
if "%cfg%"=="" set "cfg=x64Release"
set "out=test\tmp\host\%cfg%"
if not exist "%out%" mkdir "%out%"
set "crt=/MT /O2 /DNDEBUG"
if /i "%cfg:~-5%"=="Debug" set "crt=/MTd /Od /D_DEBUG"
cl /nologo %crt% /I dvm\include /I dvm\allocator /I dvm_ffi\include /Fo"%out%\host.obj" /Fe"%out%\host.exe" test\backend\acceptance\host\host.c "%cfg%\dvm.lib" "%cfg%\dvm_ffi.lib" user32.lib || exit /b 1
copy /y "%cfg%\dvm_ffi.dll" "%out%\" >nul || exit /b 1
popd
