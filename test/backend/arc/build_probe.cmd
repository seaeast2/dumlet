@echo off
setlocal
rem Run from the VS Developer Command Prompt after building dumlet.sln.
pushd "%~dp0..\..\.."
set "cfg=%~1"
if "%cfg%"=="" set "cfg=x64Debug"
set "obj=dvm\%cfg%"
set "tmp=test\tmp\arc-probe\%cfg%"
if not exist "%tmp%" mkdir "%tmp%"
set "crt=/MT /O2 /DNDEBUG"
if /i "%cfg:~-5%"=="Debug" set "crt=/MTd /Od /D_DEBUG"
rem probe.c wraps fb_allocator.c, dvm_memory.c, dvm.c and dvmi.c.
set "objects=%obj%\bm_allocator.obj %obj%\x_allocator.obj %obj%\LockGuard.obj %obj%\Fault.obj"
set "objects=%objects% %obj%\dvm_debug.obj %obj%\dvm_ffi.obj %obj%\dvm_task.obj %obj%\dvm_lexer.obj %obj%\dvm_parser.obj"
set "objects=%objects% %obj%\dvm_file.obj %obj%\dvm_htab.obj %obj%\dvm_preprocessor.obj %obj%\dvm_program.obj %obj%\util.obj"
cl /nologo %crt% /D_CRT_SECURE_NO_WARNINGS /I dvm\include /I dvm\allocator /I dvm_ffi\include /Fo"%tmp%\probe.obj" /Fe"%tmp%\probe.exe" test\backend\arc\probe.c %objects% "%cfg%\dvm_ffi.lib" user32.lib || exit /b 1
if exist "%cfg%\dvm_ffi.dll" copy /y "%cfg%\dvm_ffi.dll" "%tmp%\" >nul || exit /b 1
popd
