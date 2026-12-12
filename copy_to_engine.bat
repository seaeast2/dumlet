@echo off
cd /d "%~dp0" || exit /b 1

rem dvm.lib과 dvm.pdb 파일 이동
move /y "Win32Debug\dvm.lib" "..\engine-wrapper-cpp\dvm\Lib\x86Debug"
move /y "Win32Release\dvm.lib" "..\engine-wrapper-cpp\dvm\Lib\x86Release"
move /y "Win32Debug\dvm.pdb" "..\engine-wrapper-cpp\dvm\Lib\x86Debug"


move /y "x64Debug\dvm.lib" "..\engine-wrapper-cpp\dvm\Lib\x64Debug"
move /y "x64Release\dvm.lib" "..\engine-wrapper-cpp\dvm\Lib\x64Release"
move /y "x64Debug\dvm.pdb" "..\engine-wrapper-cpp\dvm\Lib\x64Debug"

rem 하위 폴더에서 exe, lib, dll 파일 복사
rem (dvm.lib과 dvm.pdb는 제외)
xcopy "x64Debug\*.exe" "..\engine-wrapper-cpp\dvm\dumlet" /e /y
xcopy "x64Debug\*.lib" "..\engine-wrapper-cpp\dvm\dumlet" /e /y
xcopy "x64Debug\*.dll" "..\engine-wrapper-cpp\dvm\dumlet" /e /y

xcopy "test\lib\*.cs" "..\engine-wrapper-cpp\dvm\script\lib" /e /y

xcopy "dvm\include\*.h" "..\engine-wrapper-cpp\dvm\include" /e /y


rem 완료 메시지 출력
echo "파일 복사가 완료되었습니다."