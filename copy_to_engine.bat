@echo off
setlocal
cd /d "%~dp0" || exit /b 1
rem Pass an empty directory to stage the distribution before installing it.
set "dest=%~1"
if not defined dest set "dest=%~dp0..\engine-wrapper-cpp\dvm"
rem Validate the flat, case-insensitive import namespace before copying anything.
set "duplicate_module="
for /r "stdlib" %%F in (*.dum) do (
    if defined dumlet_module_%%~nxF (
        echo Duplicate standard module %%~nxF 1>&2
        set "duplicate_module=1"
    )
    set "dumlet_module_%%~nxF=1"
)
if defined duplicate_module exit /b 1
for %%D in (dumlet include script\lib script\stdlib Lib\x86Debug Lib\x86Release Lib\x64Debug Lib\x64Release) do (
    if not exist "%dest%\%%D\" mkdir "%dest%\%%D" || exit /b 1
)
for %%F in (dl.exe dumlet.exe dvm.exe ddb.exe dvm_ffi.dll dvm_ffi.lib) do (
    copy /y "x64Debug\%%F" "%dest%\dumlet\%%F" >nul || exit /b 1
)
for %%C in (Debug Release) do (
    copy /y "Win32%%C\dvm.lib" "%dest%\Lib\x86%%C\dvm.lib" >nul || exit /b 1
    copy /y "x64%%C\dvm.lib" "%dest%\Lib\x64%%C\dvm.lib" >nul || exit /b 1
)
copy /y "Win32Debug\dvm.pdb" "%dest%\Lib\x86Debug\dvm.pdb" >nul || exit /b 1
copy /y "x64Debug\dvm.pdb" "%dest%\Lib\x64Debug\dvm.pdb" >nul || exit /b 1
copy /y "dvm\LICENSE.qbe.txt" "%dest%\LICENSE.qbe.txt" >nul || exit /b 1
for /r "stdlib" %%F in (*.dum) do (
    copy /y "%%~fF" "%dest%\script\stdlib\%%~nxF" >nul || exit /b 1
)
for %%F in (List.dum list_arc.dum ffi.dum) do (
    copy /y "test\lib\%%F" "%dest%\script\lib\%%F" >nul || exit /b 1
)
for %%F in (boxing.dum refcnt.dum) do (
    copy /y "stdlib\core\%%F" "%dest%\script\lib\%%F" >nul || exit /b 1
)
xcopy "dvm\include\*.h" "%dest%\include\" /e /y /q || exit /b 1
echo Staged dumlet in "%dest%"
